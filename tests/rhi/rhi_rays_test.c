/* Acceleration structures on the null backend, which builds nothing: what
 * they are made of, their handles and indices, what a recreated device keeps
 * of them, and the contracts of a build. */
#include "badger/assert.h"
#include "badger/rhi_rays.h"

#include "badger/test.h"

typedef struct rays
{
    tb_rhi_device *device;
    tb_rhi_buffer vertices;
    tb_rhi_buffer indices;
    tb_rhi_buffer scratch;
    tb_rhi_buffer instances;
    tb_rhi_ray_geometry geometry;
    tb_rhi_acceleration bottom;
    tb_rhi_acceleration top;
} rays;

static tb_rhi_buffer make_buffer(tb_rhi_device *device, uint64_t size, uint32_t usage,
                                 tb_rhi_memory memory)
{
    tb_rhi_buffer buffer = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device,
                                              TB_TEMPORARY(tb_rhi_buffer_desc, .size = size,
                                                           .usage = usage, .memory = memory),
                                              &buffer, NULL),
                         ==, TB_RHI_OK);
    return buffer;
}

/* A bottom structure of two triangles that may be updated, and a top one for
 * four instances. */
static rays open_rays(void)
{
    rays opened = {0};

    TB_TEST_REQUIRE_UINT(
        tb_rhi_device_create(TB_TEMPORARY(tb_rhi_device_options, .backend = TB_RHI_BACKEND_NULL),
                             &opened.device, NULL),
        ==, TB_RHI_OK);
    opened.vertices = make_buffer(opened.device, 48, TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_GPU);
    opened.indices = make_buffer(opened.device, 24, TB_RHI_BUFFER_INDEX, TB_RHI_MEMORY_GPU);
    opened.scratch = make_buffer(opened.device, 4096, TB_RHI_BUFFER_STORAGE, TB_RHI_MEMORY_GPU);
    opened.instances = make_buffer(opened.device, 256, 0, TB_RHI_MEMORY_UPLOAD);
    opened.geometry = TB_LITERAL(tb_rhi_ray_geometry){.vertices = opened.vertices,
                                                      .vertex_stride = 12,
                                                      .vertex_count = 4,
                                                      .indices = opened.indices,
                                                      .index_count = 6,
                                                      .index_format = TB_RHI_FORMAT_R32_UINT,
                                                      .opaque = true};
    TB_TEST_REQUIRE_UINT(tb_rhi_acceleration_create(
                             opened.device,
                             TB_TEMPORARY(tb_rhi_acceleration_desc, .geometries = &opened.geometry,
                                          .geometry_count = 1,
                                          .flags = TB_RHI_ACCELERATION_UPDATABLE, .name = "mesh"),
                             &opened.bottom, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_acceleration_create(
            opened.device,
            TB_TEMPORARY(tb_rhi_acceleration_desc, .max_instances = 4, .name = "scene"),
            &opened.top, NULL),
        ==, TB_RHI_OK);
    return opened;
}

static void close_rays(rays *opened)
{
    tb_rhi_acceleration_destroy(opened->device, opened->top);
    tb_rhi_acceleration_destroy(opened->device, opened->bottom);
    tb_rhi_buffer_destroy(opened->device, opened->instances);
    tb_rhi_buffer_destroy(opened->device, opened->scratch);
    tb_rhi_buffer_destroy(opened->device, opened->indices);
    tb_rhi_buffer_destroy(opened->device, opened->vertices);
    tb_rhi_device_destroy(opened->device);
}

/* A structure's memory is asked before it is made, and only one that may be
 * updated needs scratch for it. */
TB_TEST(rhi_rays, sizes_say_what_a_build_needs)
{
    rays opened = open_rays();
    tb_rhi_ray_sizes updatable = {0};
    tb_rhi_ray_sizes fixed = {0};
    tb_rhi_acceleration_desc desc = {.geometries = &opened.geometry,
                                     .geometry_count = 1,
                                     .flags = TB_RHI_ACCELERATION_UPDATABLE};

    tb_rhi_acceleration_sizes(opened.device, &desc, &updatable);
    desc.flags = 0;
    tb_rhi_acceleration_sizes(opened.device, &desc, &fixed);
    TB_TEST_EXPECT_UINT(updatable.bytes, >, 0);
    TB_TEST_EXPECT_UINT(updatable.build_scratch, >, 0);
    TB_TEST_EXPECT_UINT(updatable.update_scratch, >, 0);
    TB_TEST_EXPECT_UINT(fixed.update_scratch, ==, 0);
    close_rays(&opened);
}

/* Shaders find a top structure by its index, and never a bottom one; and a
 * frame of a build, an update and a scene over them records. */
TB_TEST(rhi_rays, a_scene_builds_and_has_an_index)
{
    rays opened = open_rays();
    tb_rhi_command_list *list = NULL;
    uint64_t submission = 0;
    const tb_rhi_ray_instance instance = {.bottom = opened.bottom,
                                          .transform = {{1, 0, 0, 5}, {0, 1, 0, 6}, {0, 0, 1, 7}},
                                          .id = TB_RHI_RAY_MAX_ID,
                                          .mask = 0xFF};
    tb_rhi_acceleration_build build = {.target = opened.bottom,
                                       .geometries = &opened.geometry,
                                       .geometry_count = 1,
                                       .scratch = opened.scratch};

    TB_TEST_EXPECT_UINT(tb_rhi_acceleration_index(opened.device, opened.bottom), ==,
                        TB_RHI_NO_INDEX);
    TB_TEST_EXPECT_UINT(tb_rhi_acceleration_index(opened.device, opened.top), !=, TB_RHI_NO_INDEX);
    tb_rhi_ray_instances_write(opened.device, opened.instances, 64, &instance, 1);
    list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_build_accelerations(list, &build, 1);
    tb_rhi_cmd_acceleration_barrier(list);
    build.update = true;
    tb_rhi_cmd_build_accelerations(list, &build, 1);
    tb_rhi_cmd_acceleration_barrier(list);
    tb_rhi_cmd_build_accelerations(list,
                                   TB_TEMPORARY(tb_rhi_acceleration_build, .target = opened.top,
                                                .instances = opened.instances,
                                                .instance_offset = 64, .instance_count = 1,
                                                .scratch = opened.scratch, .scratch_offset = 256),
                                   1);
    TB_TEST_EXPECT_UINT(tb_rhi_submit(opened.device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_wait(opened.device, submission), ==, TB_RHI_OK);
    close_rays(&opened);
}

/* Handles and indices outlive the device beneath them. */
TB_TEST(rhi_rays, a_recreated_device_keeps_handles_and_indices)
{
    rays opened = open_rays();
    const uint32_t index = tb_rhi_acceleration_index(opened.device, opened.top);

    TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(opened.device, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_acceleration_index(opened.device, opened.top), ==, index);
    TB_TEST_EXPECT_UINT(tb_rhi_acceleration_index(opened.device, opened.bottom), ==,
                        TB_RHI_NO_INDEX);
    close_rays(&opened);
}

/* A none structure is ignored, and a heap with no room says so and leaves no
 * structure behind. */
TB_TEST(rhi_rays, a_full_heap_makes_no_structure)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_acceleration first = {0};
    tb_rhi_acceleration second = {0};
    const tb_rhi_acceleration_desc desc = {.max_instances = 1};

    TB_TEST_REQUIRE_UINT(
        tb_rhi_device_create(TB_TEMPORARY(tb_rhi_device_options, .backend = TB_RHI_BACKEND_NULL,
                                          .bindless_resources = 1),
                             &device, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_acceleration_create(device, &desc, &first, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_acceleration_create(device, &desc, &second, &error), ==,
                        TB_RHI_OUT_OF_MEMORY);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_RHI_OUT_OF_MEMORY);
    TB_TEST_EXPECT_UINT(second.generation, ==, 0);
    tb_rhi_acceleration_destroy(device, second);
    tb_rhi_acceleration_destroy(device, first);
    tb_rhi_device_destroy(device);
}

typedef struct mistake
{
    tb_rhi_command_list *list;
    tb_rhi_acceleration_build build;
} mistake;

static void build_mistaken(void *context)
{
    const mistake *const made = (const mistake *)context;

    tb_rhi_cmd_build_accelerations(made->list, &made->build, 1);
}

static void make_of_both(void *context)
{
    const rays *const opened = (const rays *)context;
    tb_rhi_acceleration made = {0};

    (void)tb_rhi_acceleration_create(opened->device,
                                     TB_TEMPORARY(tb_rhi_acceleration_desc,
                                                  .geometries = &opened->geometry,
                                                  .geometry_count = 1, .max_instances = 1),
                                     &made, NULL);
}

static void place_a_scene(void *context)
{
    const rays *const opened = (const rays *)context;

    tb_rhi_ray_instances_write(opened->device, opened->instances, 0,
                               TB_TEMPORARY(tb_rhi_ray_instance, .bottom = opened->top), 1);
}

/* What would have the GPU read or write past what it was given is caught
 * before the backend sees it. */
TB_TEST(rhi_rays, mistaken_builds_violate_the_contract)
{
    rays opened = {0};
    mistake made = {0};

    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    opened = open_rays();
    made.list = tb_rhi_command_list_begin(opened.device);
    TB_TEST_EXPECT_TRAP(make_of_both, &opened, "of geometries or of instances");
    TB_TEST_EXPECT_TRAP(place_a_scene, &opened, "an instance of a top structure");
    made.build = TB_LITERAL(tb_rhi_acceleration_build){
        .target = opened.top, .instance_count = 5, .scratch = opened.scratch};
    TB_TEST_EXPECT_TRAP(build_mistaken, &made, "more instances");
    made.build.instance_count = 0;
    TB_TEST_EXPECT_TRAP(build_mistaken, &made, "a scene of no instances");
    made.build.instance_count = 4;
    made.build.instances = opened.instances;
    made.build.instance_offset = 16;
    TB_TEST_EXPECT_TRAP(build_mistaken, &made, "instances off their buffer");
    made.build = TB_LITERAL(tb_rhi_acceleration_build){.target = opened.top,
                                                       .instances = opened.instances,
                                                       .instance_count = 1,
                                                       .scratch = opened.scratch,
                                                       .update = true};
    TB_TEST_EXPECT_TRAP(build_mistaken, &made, "an update of a structure");
    made.build.update = false;
    made.build.scratch_offset = 16;
    TB_TEST_EXPECT_TRAP(build_mistaken, &made, "scratch off its buffer");
    made.build.scratch_offset = 0;
    made.build.scratch = opened.vertices;
    TB_TEST_EXPECT_TRAP(build_mistaken, &made, "scratch that shaders could not write");
    tb_rhi_command_list_discard(made.list);
    close_rays(&opened);
}
