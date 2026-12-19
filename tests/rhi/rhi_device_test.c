/* The RHI's device on a backend whose GPU lags: a destroyed object's handle
 * goes at once, but the backend's object and its bindless index stay until
 * the GPU has finished the work submitted before; and a lost device says so. */
#include "rhi/rhi_internal.h"

#include "tb_test.h"

/* A backend of the null backend's objects, whose GPU finishes only what a
 * test says it has. */
typedef struct lagging
{
    uint64_t completed;
    size_t buffers_released;
    size_t waits;
    bool lose;
    bool refuse; /* a submission's lists could not be recorded */
} lagging;

static lagging gpu;

static void lagging_buffer_destroy(void *state, void *object)
{
    gpu.buffers_released++;
    tb_rhi_null_backend.buffer_destroy(state, object);
}

static tb_rhi_result lagging_submit(void *state, void *const *lists, size_t count,
                                    uint64_t submission)
{
    (void)submission;
    (void)tb_rhi_null_backend.submit(state, lists, count, 0);
    if (gpu.refuse)
    {
        return TB_RHI_OUT_OF_MEMORY;
    }
    return gpu.lose ? TB_RHI_DEVICE_LOST : TB_RHI_OK;
}

static uint64_t lagging_completed(void *state)
{
    (void)state;
    return gpu.completed;
}

static tb_rhi_device *open_lagging(tb_rhi_backend_table *table)
{
    tb_rhi_device *device = NULL;
    const tb_rhi_device_options options = {.bindless_resources = 1};

    gpu = (lagging){0};
    *table = tb_rhi_null_backend;
    table->buffer_destroy = lagging_buffer_destroy;
    table->submit = lagging_submit;
    table->completed = lagging_completed;
    TB_TEST_REQUIRE_UINT(tb_rhi_device_create_on(table, NULL, &options, &device, NULL), ==,
                         TB_RHI_OK);
    return device;
}

TB_TEST(rhi_device, an_object_outlives_its_handle_until_the_gpu_is_done)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *const device = open_lagging(&table);
    const tb_rhi_buffer_desc desc = {.size = 4, .usage = TB_RHI_BUFFER_SHADER_READ};
    tb_rhi_buffer buffer = {0};
    tb_rhi_buffer again = {0};
    uint64_t submission = 0;

    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &buffer, NULL), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, NULL, 0, &submission), ==, TB_RHI_OK);
    tb_rhi_buffer_destroy(device, buffer);
    TB_TEST_EXPECT_UINT(gpu.buffers_released, ==, 0);
    /* Its one index is not free while the GPU may still read it. */
    TB_TEST_EXPECT_UINT(tb_rhi_buffer_create(device, &desc, &again, NULL), ==,
                        TB_RHI_OUT_OF_MEMORY);

    gpu.completed = submission;
    TB_TEST_EXPECT_UINT(tb_rhi_completed(device), ==, submission);
    TB_TEST_EXPECT_UINT(gpu.buffers_released, ==, 1);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &again, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_buffer_index(device, again), ==, 0);
    tb_rhi_device_destroy(device);
    TB_TEST_EXPECT_UINT(gpu.buffers_released, ==, 2);
}

TB_TEST(rhi_device, a_lost_device_says_so_when_waited_on)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *const device = open_lagging(&table);
    uint64_t submission = 0;

    gpu.lose = true;
    /* The submission that loses the device says so, and still has a number. */
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, NULL, 0, &submission), ==, TB_RHI_DEVICE_LOST);
    TB_TEST_EXPECT_UINT(submission, ==, 1);
    TB_TEST_EXPECT_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_DEVICE_LOST);
    TB_TEST_EXPECT_UINT(tb_rhi_wait_idle(device), ==, TB_RHI_DEVICE_LOST);
    TB_TEST_EXPECT_UINT(tb_rhi_device_recreate(device, NULL), ==, TB_RHI_DEVICE_LOST);
    gpu.completed = submission;
    tb_rhi_device_destroy(device);
}

/* A backend that could not record a list runs none of a submission's lists
 * and says OUT_OF_MEMORY, as Vulkan's does. tb_rhi_submit() looked only for
 * a lost device, and gave its caller a number as if the lists had run. */
TB_TEST(rhi_device, a_submission_that_ran_nothing_says_so_and_still_has_a_number)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *const device = open_lagging(&table);
    tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
    uint64_t submission = 0;

    gpu.refuse = true;
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OUT_OF_MEMORY);
    TB_TEST_EXPECT_UINT(submission, ==, 1);
    /* The device is not lost: its GPU reaches the number, and the next
     * submission runs. */
    gpu.completed = submission;
    TB_TEST_EXPECT_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    gpu.refuse = false;
    list = tb_rhi_command_list_begin(device);
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(submission, ==, 2);
    /* The number is optional. */
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, NULL, 0, NULL), ==, TB_RHI_OK);
    gpu.completed = 3;
    tb_rhi_device_destroy(device);
}

/* The renderer drops shader handles after pipeline creation. Rebuilding a
 * pipeline must still see the original description after those slots are reused. */
TB_TEST(rhi_device, pipelines_retain_their_inputs_after_shader_slot_reuse)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *const device = open_lagging(&table);
    unsigned char code[] = {19, 23};
    char entry[] = "vs";
    char name[] = "geometry";
    char semantic[] = "POSITION";
    tb_rhi_shader_desc desc = {.stage = TB_RHI_STAGE_VERTEX,
                               .code = code,
                               .size = sizeof(code),
                               .entry = entry,
                               .name = name};
    tb_rhi_shader vertex = {0};
    tb_rhi_shader pixel = {0};
    tb_rhi_shader compute = {0};
    tb_rhi_pipeline material = {0};
    tb_rhi_pipeline depth = {0};
    tb_rhi_pipeline dispatch = {0};
    tb_rhi_vertex_attribute attr = {.semantic = semantic, .semantic_index = 2};
    tb_rhi_graphics_pipeline_desc graphics = {.name = name,
                                              .attributes = &attr,
                                              .attribute_count = 1,
                                              .buffer_count = 1,
                                              .buffers = {{.stride = 12}},
                                              .depth_write = true};

    TB_TEST_REQUIRE(tb_rhi_shader_create(device, &desc, &vertex, NULL) == TB_RHI_OK);
    desc.stage = TB_RHI_STAGE_PIXEL;
    TB_TEST_REQUIRE(tb_rhi_shader_create(device, &desc, &pixel, NULL) == TB_RHI_OK);
    graphics.vertex = vertex;
    graphics.pixel = pixel;
    TB_TEST_REQUIRE(tb_rhi_graphics_pipeline_create(device, &graphics, &material, NULL) ==
                    TB_RHI_OK);
    graphics.pixel = (tb_rhi_shader){0};
    TB_TEST_REQUIRE(tb_rhi_graphics_pipeline_create(device, &graphics, &depth, NULL) == TB_RHI_OK);
    tb_rhi_shader_destroy(device, pixel);
    tb_rhi_shader_destroy(device, vertex);

    code[0] = 47;
    entry[0] = 'c';
    name[0] = 'C';
    semantic[0] = '_';
    attr.semantic_index = 9;
    desc.stage = TB_RHI_STAGE_COMPUTE;
    TB_TEST_REQUIRE(tb_rhi_shader_create(device, &desc, &compute, NULL) == TB_RHI_OK);
    TB_TEST_EXPECT_UINT(compute.index, ==, vertex.index);
    const tb_rhi_compute_pipeline_desc kernel = {.compute = compute, .name = name};
    TB_TEST_REQUIRE(tb_rhi_compute_pipeline_create(device, &kernel, &dispatch, NULL) == TB_RHI_OK);
    tb_rhi_shader_destroy(device, compute);

    const tb_rhi_pipeline_data *const kept =
        tb_rhi_slot_of(device, TB_RHI_KIND_PIPELINE, material.index, material.generation)
            ->desc.pipeline;
    const tb_rhi_pipeline_data *const shadow =
        tb_rhi_slot_of(device, TB_RHI_KIND_PIPELINE, depth.index, depth.generation)->desc.pipeline;
    const tb_rhi_pipeline_data *const work =
        tb_rhi_slot_of(device, TB_RHI_KIND_PIPELINE, dispatch.index, dispatch.generation)
            ->desc.pipeline;
    TB_TEST_EXPECT_POINTER(shadow->first, ==, kept->first);
    TB_TEST_EXPECT_POINTER(shadow->pixel, ==, NULL);
    TB_TEST_EXPECT_UINT(kept->pixel->desc.stage, ==, TB_RHI_STAGE_PIXEL);
    TB_TEST_EXPECT_UINT(kept->graphics.buffers[0].stride, ==, 12);
    TB_TEST_EXPECT(kept->graphics.depth_write);
    TB_TEST_EXPECT_STRING(kept->graphics.name, ==, "geometry");
    TB_TEST_EXPECT_STRING(kept->graphics.attributes[0].semantic, ==, "POSITION");
    TB_TEST_EXPECT_UINT(kept->graphics.attributes[0].semantic_index, ==, 2);
    tb_rhi_pipeline_destroy(device, material);
    TB_TEST_EXPECT_STRING(shadow->first->desc.entry, ==, "vs");
    TB_TEST_EXPECT_STRING(shadow->first->desc.name, ==, "geometry");
    TB_TEST_EXPECT_UINT(((const unsigned char *)shadow->first->desc.code)[0], ==, 19);
    TB_TEST_EXPECT_UINT(((const unsigned char *)work->first->desc.code)[0], ==, 47);
    TB_TEST_EXPECT_STRING(work->compute.name, ==, "Ceometry");
    tb_rhi_device_destroy(device);
}

static tb_rhi_result fail_copy(void *old, void *fresh, const tb_rhi_device_copy *copies,
                               size_t count, tb_rhi_error *error)
{
    (void)old;
    (void)fresh;
    (void)copies;
    (void)count;
    return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "injected copy failure");
}

TB_TEST(rhi_device, an_unsuccessful_recreation_keeps_the_old_objects_and_can_be_retried)
{
    tb_rhi_backend_table table = tb_rhi_null_backend;
    tb_rhi_device *device = NULL;
    tb_rhi_buffer buffer = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    TB_TEST_REQUIRE_UINT(
        tb_rhi_device_create_on(&table, NULL, &(tb_rhi_device_options){0}, &device, NULL), ==,
        TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(device,
                             &(tb_rhi_buffer_desc){.size = 32, .memory = TB_RHI_MEMORY_UPLOAD},
                             &buffer, NULL),
        ==, TB_RHI_OK);
    tb_rhi_slot *const slot =
        tb_rhi_slot_of(device, TB_RHI_KIND_BUFFER, buffer.index, buffer.generation);
    const uint32_t word = 0x17304589u;
    uint32_t observed = 0;
    tb_rhi_buffer_write(device, buffer, 8, &word, sizeof(word));
    void *const old_object = slot->object;
    void *const old_state = device->state;
    table.device_replacement = NULL;
    TB_TEST_EXPECT_UINT(tb_rhi_device_recreate(device, &error), ==, TB_RHI_UNAVAILABLE);
    table.device_replacement = tb_rhi_null_backend.device_replacement;
    table.device_copy = NULL;
    TB_TEST_EXPECT_UINT(tb_rhi_device_recreate(device, &error), ==, TB_RHI_UNAVAILABLE);
    table.device_copy = fail_copy;
    TB_TEST_EXPECT_UINT(tb_rhi_device_recreate(device, &error), ==, TB_RHI_SYSTEM_ERROR);
    TB_TEST_EXPECT_STRING(error.message, ==, "injected copy failure");
    TB_TEST_EXPECT_POINTER(slot->object, ==, old_object);
    TB_TEST_EXPECT_POINTER(device->state, ==, old_state);
    table.device_copy = tb_rhi_null_backend.device_copy;
    TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(device, &error), ==, TB_RHI_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    table.buffer_read(device->state, slot->object, 8, &observed, sizeof(observed));
    TB_TEST_EXPECT_UINT(observed, ==, word);
    tb_rhi_device_destroy(device);
}

/* Simulate a submission that never finishes. Recovery must build from the CPU
 * descriptions, without waiting for that fence or copying from the old state. */
static tb_rhi_result lost_wait(void *state, uint64_t submission)
{
    (void)state;
    (void)submission;
    gpu.waits++;
    return TB_RHI_DEVICE_LOST;
}

TB_TEST(rhi_device, recovery_retires_unfinished_submissions_without_reading_the_lost_gpu)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *const device = open_lagging(&table);
    tb_rhi_buffer retired = {0}, buffer = {0};
    const tb_rhi_buffer_desc desc = {.size = 4, .memory = TB_RHI_MEMORY_READBACK};
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &buffer, NULL), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &retired, NULL), ==, TB_RHI_OK);
    tb_rhi_slot *const slot =
        tb_rhi_slot_of(device, TB_RHI_KIND_BUFFER, buffer.index, buffer.generation);
    const uint32_t sentinel = 0xd07af88du;
    table.buffer_write(device->state, slot->object, 0, &sentinel, sizeof(sentinel));
    TB_TEST_EXPECT_UINT(tb_rhi_device_recover(device, NULL), ==, TB_RHI_SYSTEM_ERROR);
    gpu.lose = true;
    uint64_t failed = 0;
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, NULL, 0, &failed), ==, TB_RHI_DEVICE_LOST);
    tb_rhi_buffer_destroy(device, retired);
    TB_TEST_EXPECT_UINT(gpu.buffers_released, ==, 0);
    table.device_copy = fail_copy;
    table.wait = lost_wait;
    TB_TEST_REQUIRE_UINT(tb_rhi_device_recover(device, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(gpu.buffers_released, ==, 2);
    TB_TEST_EXPECT_UINT(gpu.waits, ==, 0);
    table.completed = tb_rhi_null_backend.completed;
    table.wait = tb_rhi_null_backend.wait;
    table.submit = tb_rhi_null_backend.submit;
    TB_TEST_EXPECT_UINT(tb_rhi_completed(device), ==, failed);
    uint32_t value = sentinel;
    tb_rhi_buffer_read(device, buffer, 0, &value, sizeof(value));
    /* New null buffers are zeroed. The original bytes were never transferred. */
    TB_TEST_EXPECT_UINT(value, ==, 0);
    uint64_t next = 0;
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, NULL, 0, &next), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(next, ==, failed + 1);
    tb_rhi_device_destroy(device);
}

/* ---------------------------------------------------------------------------
 * A swap chain whose backend refuses to resize it.
 * ------------------------------------------------------------------------- */

/* A swap chain of two images that a test tells how to answer a resize. */
typedef struct fake_chain
{
    int images[2];        /* what its image objects point to */
    tb_rhi_result resize; /* what the next resize returns */
    bool keeps;           /* a refused resize leaves it the images it had */
    uint32_t width;       /* of the images it has now */
    size_t presents;
    size_t currents;
} fake_chain;

static fake_chain screen;

static void fake_chain_images(tb_rhi_swap_chain_images *images, uint32_t width)
{
    *images = (tb_rhi_swap_chain_images){.objects = {&screen.images[0], &screen.images[1]},
                                         .count = 2,
                                         .width = width,
                                         .height = 8,
                                         .format = TB_RHI_FORMAT_B8G8R8A8_UNORM};
    screen.width = width;
}

static tb_rhi_result fake_chain_create(void *state, struct tb_window *window,
                                       const tb_rhi_swap_chain_desc *desc, void **chain,
                                       tb_rhi_swap_chain_images *images, tb_rhi_error *error)
{
    (void)state;
    (void)window;
    (void)desc;
    (void)error;
    fake_chain_images(images, 16);
    *chain = &screen;
    return TB_RHI_OK;
}

static void fake_chain_destroy(void *state, void *chain)
{
    (void)state;
    (void)chain;
}

static uint32_t fake_chain_current(void *state, void *chain)
{
    (void)state;
    (void)chain;
    screen.currents++;
    return 1;
}

static tb_rhi_result fake_chain_present(void *state, void *chain)
{
    (void)state;
    (void)chain;
    screen.presents++;
    return TB_RHI_OK;
}

static tb_rhi_result fake_chain_resize(void *state, void *chain, uint32_t width, uint32_t height,
                                       bool vsync, tb_rhi_swap_chain_images *images,
                                       tb_rhi_error *error)
{
    (void)state;
    (void)chain;
    (void)height;
    (void)vsync;
    (void)error;
    if (screen.resize != TB_RHI_OK)
    {
        images->kept = screen.keeps;
        return screen.resize;
    }
    fake_chain_images(images, width);
    return TB_RHI_OK;
}

static tb_rhi_swap_chain *open_fake_chain(tb_rhi_backend_table *table, tb_rhi_device **device)
{
    static int window_stand_in;
    tb_rhi_swap_chain *chain = NULL;

    *device = open_lagging(table);
    screen = (fake_chain){0};
    table->swap_chain_create = fake_chain_create;
    table->swap_chain_destroy = fake_chain_destroy;
    table->swap_chain_current = fake_chain_current;
    table->swap_chain_present = fake_chain_present;
    table->swap_chain_resize = fake_chain_resize;
    /* The backend above never looks at its window. */
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(*device, (struct tb_window *)&window_stand_in,
                                                  &(tb_rhi_swap_chain_desc){.images = 2}, &chain,
                                                  NULL),
                         ==, TB_RHI_OK);
    return chain;
}

/* The images' handles were taken away before the backend was asked to
 * resize. A backend that refused, as Vulkan, OpenGL and Metal do for a
 * window of no pixels, left the chain with images and no handle for them,
 * and tb_rhi_swap_chain_current() failed its assertion until a later resize
 * succeeded. The chain now goes on with the images, and the handles, it
 * had. */
TB_TEST(rhi_device, a_swap_chain_whose_resize_is_refused_keeps_the_images_it_had)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *device = NULL;
    tb_rhi_swap_chain *const chain = open_fake_chain(&table, &device);
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_texture_desc desc = {0};
    const tb_rhi_texture before = tb_rhi_swap_chain_current(chain);

    screen.resize = TB_RHI_UNAVAILABLE;
    screen.keeps = true;
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_resize(chain, 0, 0, true, &error), ==,
                        TB_RHI_UNAVAILABLE);
    const tb_rhi_texture after = tb_rhi_swap_chain_current(chain);
    TB_TEST_EXPECT_UINT(after.index, ==, before.index);
    TB_TEST_EXPECT_UINT(after.generation, ==, before.generation);
    tb_rhi_texture_desc_of(device, after, &desc);
    TB_TEST_EXPECT_UINT(desc.width, ==, 16);
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(screen.presents, ==, 1);

    /* A resize that succeeds changes the images, and their handles. */
    screen.resize = TB_RHI_OK;
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_resize(chain, 32, 8, true, &error), ==, TB_RHI_OK);
    tb_rhi_texture_desc_of(device, tb_rhi_swap_chain_current(chain), &desc);
    TB_TEST_EXPECT_UINT(desc.width, ==, 32);
    tb_rhi_swap_chain_destroy(chain);
    tb_rhi_device_destroy(device);
}

/* A backend that released its images before it failed, as Direct3D's must
 * before it resizes, leaves the chain with none: it names no image and
 * presents nothing, without failing an assertion, until a resize succeeds. */
TB_TEST(rhi_device, a_swap_chain_left_without_images_names_none_until_it_is_resized)
{
    tb_rhi_backend_table table = {0};
    tb_rhi_device *device = NULL;
    tb_rhi_swap_chain *const chain = open_fake_chain(&table, &device);
    tb_rhi_texture_desc desc = {0};

    screen.resize = TB_RHI_SYSTEM_ERROR;
    screen.keeps = false;
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_resize(chain, 32, 8, true, NULL), ==,
                        TB_RHI_SYSTEM_ERROR);
    screen.currents = 0;
    const tb_rhi_texture none = tb_rhi_swap_chain_current(chain);
    TB_TEST_EXPECT_UINT(none.index, ==, 0);
    TB_TEST_EXPECT_UINT(none.generation, ==, 0);
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_UNAVAILABLE);
    /* The backend is asked for neither: it has no image to name or show. */
    TB_TEST_EXPECT_UINT(screen.currents, ==, 0);
    TB_TEST_EXPECT_UINT(screen.presents, ==, 0);

    screen.resize = TB_RHI_OK;
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_resize(chain, 32, 8, true, NULL), ==, TB_RHI_OK);
    tb_rhi_texture_desc_of(device, tb_rhi_swap_chain_current(chain), &desc);
    TB_TEST_EXPECT_UINT(desc.width, ==, 32);
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
    tb_rhi_swap_chain_destroy(chain);
    tb_rhi_device_destroy(device);
}
