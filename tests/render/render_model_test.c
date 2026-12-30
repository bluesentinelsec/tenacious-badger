/* Models drawn on the null backend, which every platform runs: a file is
 * loaded with its textures from beside it, a caller changes its materials,
 * each way of posing one draws, and a failure says which file and why. */
#include "badger/fmt.h"
#include "badger/render_model.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "badger/window.h"
#include "badger/zip.h"

#include "badger/test.h"
#include "render_model_sample.h"
#include "test_data.h"

/* The files of tests/data/gltf, by their paths in it. */
extern const tb_test_file tb_gltf_files[];
extern const size_t tb_gltf_files_count;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

static void open_screen(screen *opened)
{
    tb_renderer_options options = {0};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "models", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

typedef struct heard
{
    size_t count;
    char last[64];
    bool no_decals;
} heard;

/* Note each material, and make it matte. */
static void hear_material(void *context, const tb_model_material *source, tb_material_desc *desc)
{
    heard *const notes = (heard *)context;

    notes->count++;
    (void)tb_fmt_buffer(notes->last, sizeof(notes->last), "%s", source->name);
    notes->no_decals = desc->no_decals;
    desc->roughness = 1.0f;
}

/* The caller is asked about every material the file has, and glTF's default. */
TB_TEST(render_model, a_caller_changes_each_material)
{
    screen opened = {0};
    heard notes = {0};
    tb_render_model *model = NULL;

    open_screen(&opened);
    tb_model *const source = render_model_sample();
    TB_TEST_REQUIRE_UINT(
        tb_render_model_create(
            opened.renderer, source,
            TB_TEMPORARY(tb_render_model_options, .material = hear_material, .context = &notes),
            &model, NULL),
        ==, TB_MODEL_OK);
    TB_TEST_EXPECT_UINT(notes.count, ==, tb_model_contents_of(source)->material_count);
    TB_TEST_EXPECT_POINTER(tb_render_model_contents(model), ==, tb_model_contents_of(source));
    tb_render_model_destroy(opened.renderer, model);
    /* A borrowed model outlives what was made of it. */
    TB_TEST_EXPECT_UINT(tb_model_contents_of(source)->clip_count, ==, 1);
    tb_model_destroy(source);
    close_screen(&opened);
}

/* What has a skin or clips moves, and wears no decals; what has neither does. */
TB_TEST(render_model, only_what_stands_still_takes_decals)
{
    /* A triangle, its corners in the file itself. */
    static const char still[] =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{"
        "\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],\"buffers\":[{\"byteLength\":36,"
        "\"uri\":"
        "\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\"}]}";
    screen opened = {0};
    tb_model *sources[2] = {0};

    open_screen(&opened);
    sources[0] = render_model_sample();
    TB_TEST_REQUIRE_UINT(
        tb_model_decode(still, sizeof(still) - 1u, NULL, NULL, NULL, &sources[1], NULL), ==,
        TB_MODEL_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sources); index++)
    {
        tb_render_model *model = NULL;
        heard notes = {0};
        const tb_render_model_options options = {.material = hear_material, .context = &notes};

        TB_TEST_CONTEXT("model %d", (int)index);
        TB_TEST_REQUIRE_UINT(
            tb_render_model_create(opened.renderer, sources[index], &options, &model, NULL), ==,
            TB_MODEL_OK);
        TB_TEST_REQUIRE_UINT(notes.count, >=, 1);
        TB_TEST_EXPECT(notes.no_decals == (index == 0));
        tb_render_model_destroy(opened.renderer, model);
        tb_model_destroy(sources[index]);
    }
    close_screen(&opened);
}

/* A model draws at rest, by a clip, by layers, and by a pose of the
 * caller's. */
TB_TEST(render_model, each_way_of_posing_draws)
{
    screen opened = {0};
    tb_render_model *model = NULL;
    tb_mat4 pose[8] = TB_ZERO;
    const tb_camera camera = tb_camera_orthographic(2.0f);

    open_screen(&opened);
    tb_model *const source = render_model_sample();
    TB_TEST_REQUIRE_UINT(tb_render_model_create(opened.renderer, source, NULL, &model, NULL), ==,
                         TB_MODEL_OK);
    const tb_anim_clip *const go = tb_render_model_clip(model, "go");
    TB_TEST_REQUIRE_POINTER(go, !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_render_model_clip(model, "stay"), ==, NULL);
    TB_TEST_REQUIRE_UINT(tb_render_model_contents(model)->node_count, <=, TB_TEST_COUNT_OF(pose));
    for (size_t node = 0; node < TB_TEST_COUNT_OF(pose); node++)
    {
        pose[node] = tb_mat4_identity();
    }
    const tb_anim_layer layers[2] = {{.clip = go, .weight = 1.0f},
                                     {.clip = go, .time = 1.0f, .weight = 1.0f}};
    const tb_render_model_draw draws[4] = {
        {.model = model, .transform = tb_mat4_identity()},
        {.model = model, .transform = tb_mat4_identity(), .clip = go, .time = 0.5f},
        {.model = model, .transform = tb_mat4_identity(), .layers = layers, .layer_count = 2},
        {.model = model, .transform = tb_mat4_identity(), .pose = pose}};
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(draws); index++)
    {
        tb_renderer_draw_model(opened.renderer, &draws[index]);
    }
    TB_TEST_EXPECT_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    tb_render_model_destroy(opened.renderer, model);
    tb_render_model_destroy(opened.renderer, NULL);
    tb_model_destroy(source);
    close_screen(&opened);
}

/* Write the model files to a ZIP archive in a buffer, and mount it. */
static tb_vfs *mount_models(tb_stream *buffer)
{
    size_t length = 0;
    tb_vfs *const vfs = tb_vfs_create(NULL);

    tb_stream_open_buffer(NULL, buffer);
    tb_zip_writer *const writer = tb_zip_writer_create(buffer, NULL);
    for (size_t index = 0; index < tb_gltf_files_count; index++)
    {
        const tb_test_file *const file = &tb_gltf_files[index];
        const tb_zip_entry entry = {.name = file->name,
                                    .name_length = tb_str_length(file->name),
                                    .type = TB_ZIP_FILE,
                                    .method = TB_ZIP_DEFLATED,
                                    .size = file->length};
        TB_TEST_REQUIRE_UINT(tb_zip_write_entry(writer, &entry, 6), ==, TB_ZIP_OK);
        TB_TEST_REQUIRE_UINT(tb_zip_write_data(writer, file->bytes, file->length), ==, TB_ZIP_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_zip_writer_finish(writer), ==, TB_ZIP_OK);
    tb_zip_writer_destroy(writer);
    const unsigned char *const pack = tb_stream_buffer_bytes(buffer, &length);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_archive_memory(vfs, "", 0, pack, length, NULL, 0), ==,
                         TB_VFS_OK);
    return vfs;
}

/* One call takes a file to something to draw, its texture found beside it. */
TB_TEST(render_model, a_file_loads_with_its_texture)
{
    screen opened = {0};
    tb_render_model *model = NULL;
    tb_model_error error = TB_ZERO;
    const tb_camera camera = tb_camera_orthographic(2.0f);

    tb_stream buffer = {0};

    open_screen(&opened);
    tb_vfs *const vfs = mount_models(&buffer);
    TB_TEST_REQUIRE_UINT(
        tb_render_model_load(opened.renderer, vfs, "coin-gold.glb", NULL, &model, &error), ==,
        TB_MODEL_OK);
    TB_TEST_EXPECT_UINT(tb_render_model_contents(model)->image_count, ==, 1);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_model(opened.renderer, TB_TEMPORARY(tb_render_model_draw, .model = model,
                                                         .transform = tb_mat4_identity()));
    TB_TEST_EXPECT_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    tb_render_model_destroy(opened.renderer, model);
    tb_vfs_destroy(vfs);
    (void)tb_stream_close(&buffer);
    close_screen(&opened);
}

TB_TEST(render_model, a_missing_file_is_named)
{
    screen opened = {0};
    tb_render_model *model = NULL;
    tb_model_error error = TB_ZERO;

    open_screen(&opened);
    TB_TEST_EXPECT_UINT(
        tb_render_model_load(opened.renderer, NULL, "no/such.glb", NULL, &model, &error), ==,
        TB_MODEL_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(model, ==, NULL);
    TB_TEST_EXPECT_UINT(tb_str_find(error.message, 0, TB_STR_END, "no/such.glb"), !=,
                        TB_STR_NOT_FOUND);
    close_screen(&opened);
}
