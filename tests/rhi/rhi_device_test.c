/* The RHI's device on a backend whose GPU lags: a destroyed object's handle
 * goes at once, but the backend's object and its bindless index stay until
 * the GPU has finished the work submitted before; and a lost device says so. */
#include "rhi/rhi_internal.h"

#include "badger/memory.h"
#include "badger/rhi_native.h"

#include "badger/test.h"

/* A backend of the null backend's objects, whose GPU finishes only what a
 * test says it has. */
typedef struct lagging
{
    uint64_t completed;
    size_t buffers_released;
    size_t waits;
    bool lose;
    tb_rhi_result refuse; /* What a submission returns when the device is not lost. */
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
    return gpu.lose ? TB_RHI_DEVICE_LOST : gpu.refuse;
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

    gpu = TB_LITERAL(lagging){0};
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
    tb_rhi_backend_table table = TB_ZERO;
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
    tb_rhi_backend_table table = TB_ZERO;
    tb_rhi_device *const device = open_lagging(&table);
    uint64_t submission = 0;

    gpu.lose = true;
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, NULL, 0, &submission), ==, TB_RHI_DEVICE_LOST);
    TB_TEST_EXPECT_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_DEVICE_LOST);
    TB_TEST_EXPECT_UINT(tb_rhi_wait_idle(device), ==, TB_RHI_DEVICE_LOST);
    TB_TEST_EXPECT_UINT(tb_rhi_device_recreate(device, NULL), ==, TB_RHI_DEVICE_LOST);
    gpu.completed = submission;
    tb_rhi_device_destroy(device);
}

/* A backend's failure to submit, other than a lost device, is the caller's to
 * know: the lists ran none of their commands (#721). The submission still
 * has its number, which completes, so that waiting on it does not hang. */
TB_TEST(rhi_device, a_submission_the_backend_refuses_says_so)
{
    tb_rhi_backend_table table = TB_ZERO;
    tb_rhi_device *const device = open_lagging(&table);
    tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
    uint64_t submission = 0;

    gpu.refuse = TB_RHI_OUT_OF_MEMORY;
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OUT_OF_MEMORY);
    TB_TEST_EXPECT_UINT(submission, ==, 1);
    gpu.refuse = TB_RHI_OK;
    list = tb_rhi_command_list_begin(device);
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(submission, ==, 2);
    gpu.completed = submission;
    tb_rhi_device_destroy(device);
}

/* A resize the backend refuses, as Vulkan, OpenGL and Metal refuse a window
 * of no pixels, leaves the swap chain with the images it had, so that the
 * next frame still has one to draw to (#721). */
static tb_rhi_result refusing_resize(void *state, void *chain, uint32_t width, uint32_t height,
                                     bool vsync, tb_rhi_swap_chain_images *images,
                                     tb_rhi_error *error)
{
    (void)state;
    (void)chain;
    (void)width;
    (void)height;
    (void)vsync;
    (void)images;
    (void)error;
    return TB_RHI_UNAVAILABLE;
}

/* A swap chain of two images that needs no window: one byte each, in the
 * chain's own block. */
typedef struct windowless_chain
{
    unsigned char images[2];
} windowless_chain;

static tb_rhi_result windowless_create(void *state, struct tb_window *window,
                                       const tb_rhi_swap_chain_desc *desc, void **chain,
                                       tb_rhi_swap_chain_images *images, tb_rhi_error *error)
{
    (void)state;
    (void)window;
    (void)error;
    windowless_chain *const made = (windowless_chain *)tb_calloc(1, sizeof(*made));
    *images = TB_LITERAL(tb_rhi_swap_chain_images){.objects = {&made->images[0], &made->images[1]},
                                                   .count = 2,
                                                   .width = 4,
                                                   .height = 4,
                                                   .format = desc->format};
    *chain = made;
    return TB_RHI_OK;
}

static void windowless_destroy(void *state, void *chain)
{
    (void)state;
    tb_free(chain);
}

static uint32_t windowless_current(void *state, void *chain)
{
    (void)state;
    (void)chain;
    return 0;
}

TB_TEST(rhi_device, a_refused_resize_keeps_the_swap_chain_usable)
{
    tb_rhi_backend_table table = TB_ZERO;
    tb_rhi_device *const device = open_lagging(&table);
    tb_rhi_swap_chain *chain = NULL;
    /* The fake chain never looks at its window. */
    struct tb_window *const window = (struct tb_window *)&gpu;

    table.swap_chain_create = windowless_create;
    table.swap_chain_destroy = windowless_destroy;
    table.swap_chain_current = windowless_current;
    table.swap_chain_resize = refusing_resize;
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(device, window,
                                                  TB_TEMPORARY(tb_rhi_swap_chain_desc, .images = 2),
                                                  &chain, NULL),
                         ==, TB_RHI_OK);
    const tb_rhi_texture before = tb_rhi_swap_chain_current(chain);
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_resize(chain, 0, 0, false, NULL), ==, TB_RHI_UNAVAILABLE);
    const tb_rhi_texture after = tb_rhi_swap_chain_current(chain);
    TB_TEST_EXPECT_UINT(after.index, ==, before.index);
    TB_TEST_EXPECT_UINT(after.generation, ==, before.generation);
    tb_rhi_swap_chain_destroy(chain);
    tb_rhi_device_destroy(device);
}

/* The renderer drops shader handles after pipeline creation. Rebuilding a
 * pipeline must still see the original description after those slots are reused. */
TB_TEST(rhi_device, pipelines_retain_their_inputs_after_shader_slot_reuse)
{
    tb_rhi_backend_table table = TB_ZERO;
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
    tb_rhi_graphics_pipeline_desc graphics = {.attributes = &attr,
                                              .attribute_count = 1,
                                              .buffers = {{.stride = 12}},
                                              .buffer_count = 1,
                                              .depth_write = true,
                                              .name = name};

    TB_TEST_REQUIRE(tb_rhi_shader_create(device, &desc, &vertex, NULL) == TB_RHI_OK);
    desc.stage = TB_RHI_STAGE_PIXEL;
    TB_TEST_REQUIRE(tb_rhi_shader_create(device, &desc, &pixel, NULL) == TB_RHI_OK);
    graphics.vertex = vertex;
    graphics.pixel = pixel;
    TB_TEST_REQUIRE(tb_rhi_graphics_pipeline_create(device, &graphics, &material, NULL) ==
                    TB_RHI_OK);
    graphics.pixel = TB_LITERAL(tb_rhi_shader){0};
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
    TB_TEST_REQUIRE_UINT(tb_rhi_device_create_on(
                             &table, NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &device, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device,
                                              TB_TEMPORARY(tb_rhi_buffer_desc, .size = 32,
                                                           .memory = TB_RHI_MEMORY_UPLOAD),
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
    tb_rhi_backend_table table = TB_ZERO;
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
    uint64_t after = 0;
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, NULL, 0, &after), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(after, ==, failed + 1);
    tb_rhi_device_destroy(device);
}

/* A backend that gives its API's own objects, each known by its address. */
typedef struct giving
{
    int device;
    int texture;
    int list;
    size_t ended;
    const tb_rhi_swap_chain_hook *hook;
} giving;

static giving given;

static void give_device(void *state, tb_rhi_native_device *native)
{
    (void)state;
    native->device = &given.device;
}

static void *give_texture(void *object)
{
    TB_TEST_EXPECT(object != NULL);
    return &given.texture;
}

static uint32_t give_state(tb_rhi_state state)
{
    return (uint32_t)state + 100u;
}

static void *give_list(void *list)
{
    TB_TEST_EXPECT(list != NULL);
    return &given.list;
}

static void end_list(void *list)
{
    TB_TEST_EXPECT(list != NULL);
    given.ended++;
}

static void take_hook(void *state, const tb_rhi_swap_chain_hook *hook)
{
    (void)state;
    given.hook = hook;
}

static void change_chain(void *user, void **swap_chain)
{
    (void)user;
    (void)swap_chain;
}

/* What such a backend gives reaches the caller, looked up from the RHI's own
 * handles; a pipeline set before native commands must be set again after. */
TB_TEST(rhi_device, a_backends_own_objects_reach_the_caller)
{
    static const tb_rhi_native_table native = {.device = give_device,
                                               .texture = give_texture,
                                               .state = give_state,
                                               .list_begin = give_list,
                                               .list_end = end_list,
                                               .hook_swap_chains = take_hook};
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    const tb_rhi_swap_chain_hook hook = {.attach = change_chain, .detach = change_chain};
    const tb_rhi_texture_desc desc = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                      .width = 4,
                                      .height = 4,
                                      .usage = TB_RHI_TEXTURE_SAMPLED};
    tb_rhi_device *device = NULL;
    tb_rhi_native_device objects = {0};
    tb_rhi_texture texture = {0};

    given = TB_LITERAL(giving){0};
    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &device, NULL), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(device, &desc, &texture, NULL), ==, TB_RHI_OK);
    const tb_rhi_backend_table *const own = device->table;
    tb_rhi_backend_table table = *own;
    table.native = &native;
    device->table = &table;
    TB_TEST_EXPECT(tb_rhi_native_device_of(device, &objects));
    TB_TEST_EXPECT(objects.device == &given.device);
    TB_TEST_EXPECT(tb_rhi_native_texture(device, texture) == &given.texture);
    TB_TEST_EXPECT_UINT(tb_rhi_native_state(device, TB_RHI_STATE_SHADER_READ), ==,
                        (uint32_t)TB_RHI_STATE_SHADER_READ + 100u);
    TB_TEST_EXPECT(tb_rhi_device_hook_swap_chains(device, &hook));
    TB_TEST_EXPECT(given.hook == &hook);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
    TB_TEST_EXPECT(tb_rhi_cmd_begin_native(list) == &given.list);
    list->has_pipeline = true;
    tb_rhi_cmd_end_native(list);
    TB_TEST_EXPECT_UINT(given.ended, ==, 1u);
    TB_TEST_EXPECT(!list->has_pipeline);
    tb_rhi_command_list_discard(list);
    device->table = own;
    tb_rhi_texture_destroy(device, texture);
    tb_rhi_device_destroy(device);
}
