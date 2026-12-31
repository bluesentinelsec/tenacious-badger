#include "ray_tracer.h"

#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/rhi_rays.h"
#include "badger/str.h"
#include "engine_test.h"

#include "badger/test.h"
#include "test_data.h"

enum
{
    RAYS = 8,
    SCRATCH = 1 << 20
};

typedef struct tracer
{
    tb_rhi_device *device;
    tb_rhi_buffer vertices;
    tb_rhi_buffer indices;
    tb_rhi_buffer instances;
    tb_rhi_buffer scratch;
    tb_rhi_buffer output;
    tb_rhi_buffer readback;
    tb_rhi_ray_geometry geometry;
    tb_rhi_acceleration bottom;
    tb_rhi_acceleration top;
    tb_rhi_shader shader;
    tb_rhi_pipeline pipeline;
} tracer;

/* What a ray met: one more than the instance's id, or 0, and how far. */
typedef struct answer
{
    uint32_t instance;
    float distance;
} answer;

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

static tb_rhi_acceleration make_acceleration(tb_rhi_device *device,
                                             const tb_rhi_acceleration_desc *desc)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_acceleration made = {0};
    tb_rhi_ray_sizes sizes = {0};

    tb_rhi_acceleration_sizes(device, desc, &sizes);
    TB_TEST_REQUIRE_UINT(sizes.build_scratch, <=, SCRATCH);
    TB_TEST_REQUIRE_UINT(sizes.update_scratch, <=, SCRATCH);
    const tb_rhi_result result = tb_rhi_acceleration_create(device, desc, &made, &error);
    TB_TEST_CONTEXT("acceleration structure: %s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    return made;
}

static void make_pipeline(tracer *made, const void *code, size_t size)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    TB_TEST_REQUIRE_UINT(
        tb_rhi_shader_create(made->device,
                             TB_TEMPORARY(tb_rhi_shader_desc, .stage = TB_RHI_STAGE_COMPUTE,
                                          .code = code, .size = size),
                             &made->shader, NULL),
        ==, TB_RHI_OK);
    const tb_rhi_result result = tb_rhi_compute_pipeline_create(
        made->device,
        TB_TEMPORARY(tb_rhi_compute_pipeline_desc, .compute = made->shader, .name = "trace"),
        &made->pipeline, &error);
    TB_TEST_CONTEXT("pipeline: %s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
}

/* A triangle about the origin, half a unit each way, wound counter-clockwise
 * from +Z, where the rays come from. */
static tracer open_tracer(tb_rhi_device *device, const void *code, size_t size)
{
    static const float corners[9] = {-0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0, 0.5f, 0};
    static const uint16_t indices[3] = {0, 1, 2};
    tracer made = {.device = device};

    made.vertices =
        make_buffer(made.device, sizeof(corners), TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_UPLOAD);
    made.indices = make_buffer(made.device, 8, TB_RHI_BUFFER_INDEX, TB_RHI_MEMORY_UPLOAD);
    made.instances =
        make_buffer(made.device, 2 * TB_RHI_RAY_INSTANCE_BYTES, 0, TB_RHI_MEMORY_UPLOAD);
    made.scratch = make_buffer(made.device, SCRATCH, TB_RHI_BUFFER_STORAGE, TB_RHI_MEMORY_GPU);
    made.output =
        make_buffer(made.device, RAYS * sizeof(answer), TB_RHI_BUFFER_STORAGE, TB_RHI_MEMORY_GPU);
    made.readback = make_buffer(made.device, RAYS * sizeof(answer), 0, TB_RHI_MEMORY_READBACK);
    tb_rhi_buffer_write(made.device, made.vertices, 0, corners, sizeof(corners));
    tb_rhi_buffer_write(made.device, made.indices, 0, indices, sizeof(indices));
    made.geometry = TB_LITERAL(tb_rhi_ray_geometry){.vertices = made.vertices,
                                                    .vertex_stride = 12,
                                                    .vertex_count = 3,
                                                    .indices = made.indices,
                                                    .index_count = 3,
                                                    .index_format = TB_RHI_FORMAT_R16_UINT,
                                                    .opaque = true};
    made.bottom = make_acceleration(
        made.device, TB_TEMPORARY(tb_rhi_acceleration_desc, .geometries = &made.geometry,
                                  .geometry_count = 1, .name = "triangle"));
    made.top =
        make_acceleration(made.device, TB_TEMPORARY(tb_rhi_acceleration_desc, .max_instances = 2,
                                                    .flags = TB_RHI_ACCELERATION_DYNAMIC |
                                                             TB_RHI_ACCELERATION_UPDATABLE,
                                                    .name = "scene"));
    make_pipeline(&made, code, size);
    return made;
}

static void close_tracer(tracer *made)
{
    tb_rhi_pipeline_destroy(made->device, made->pipeline);
    tb_rhi_shader_destroy(made->device, made->shader);
    tb_rhi_acceleration_destroy(made->device, made->top);
    tb_rhi_acceleration_destroy(made->device, made->bottom);
    tb_rhi_buffer_destroy(made->device, made->readback);
    tb_rhi_buffer_destroy(made->device, made->output);
    tb_rhi_buffer_destroy(made->device, made->scratch);
    tb_rhi_buffer_destroy(made->device, made->instances);
    tb_rhi_buffer_destroy(made->device, made->indices);
    tb_rhi_buffer_destroy(made->device, made->vertices);
}

/* Build or update the scene of `count` instances, two at most, and trace it. */
static void trace_instances(tracer *made, const tb_rhi_ray_instance *instances, uint32_t count,
                            bool update, void *answers)
{
    const uint32_t constants[2] = {tb_rhi_acceleration_index(made->device, made->top),
                                   tb_rhi_buffer_storage_index(made->device, made->output)};
    tb_rhi_command_list *list = NULL;
    uint64_t submission = 0;

    tb_rhi_ray_instances_write(made->device, made->instances, 0, instances, count);
    list = tb_rhi_command_list_begin(made->device);
    tb_rhi_cmd_barriers(
        list,
        TB_TEMPORARY_ARRAY(
            tb_rhi_barrier,
            {.buffer = made->scratch, .before = TB_RHI_STATE_COMMON, .after = TB_RHI_STATE_STORAGE},
            {.buffer = made->output, .before = TB_RHI_STATE_COMMON, .after = TB_RHI_STATE_STORAGE}),
        2);
    if (!update)
    {
        tb_rhi_cmd_build_accelerations(list,
                                       TB_TEMPORARY(tb_rhi_acceleration_build,
                                                    .target = made->bottom,
                                                    .geometries = &made->geometry,
                                                    .geometry_count = 1, .scratch = made->scratch),
                                       1);
        tb_rhi_cmd_acceleration_barrier(list);
    }
    tb_rhi_cmd_build_accelerations(
        list,
        TB_TEMPORARY(tb_rhi_acceleration_build, .target = made->top, .instances = made->instances,
                     .instance_count = count, .scratch = made->scratch, .update = update),
        1);
    tb_rhi_cmd_acceleration_barrier(list);
    tb_rhi_cmd_pipeline(list, made->pipeline);
    tb_rhi_cmd_push_constants(list, constants, sizeof(constants));
    tb_rhi_cmd_dispatch(list, 1, 1, 1);
    tb_rhi_cmd_barriers(list,
                        TB_TEMPORARY_ARRAY(tb_rhi_barrier,
                                           {.buffer = made->output,
                                            .before = TB_RHI_STATE_STORAGE,
                                            .after = TB_RHI_STATE_COPY_SOURCE},
                                           {.buffer = made->scratch,
                                            .before = TB_RHI_STATE_STORAGE,
                                            .after = TB_RHI_STATE_COMMON}),
                        2);
    tb_rhi_cmd_copy_buffer(list, made->readback, 0, made->output, 0, RAYS * sizeof(answer));
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .buffer = made->output,
                                          .before = TB_RHI_STATE_COPY_SOURCE,
                                          .after = TB_RHI_STATE_COMMON));
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(made->device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(made->device, submission), ==, TB_RHI_OK);
    tb_rhi_buffer_read(made->device, made->readback, 0, answers, RAYS * sizeof(answer));
}

/* Place the triangle twice, at 1 and at `second` along X, the second three
 * nearer the rays, and trace it. */
static void trace(tracer *made, float second, uint8_t second_mask, bool update,
                  answer answers[RAYS])
{
    const tb_rhi_ray_instance instances[2] = {
        {.bottom = made->bottom,
         .transform = {{1, 0, 0, 1}, {0, 1, 0, 0}, {0, 0, 1, 0}},
         .id = 40,
         .mask = 0xFF},
        {.bottom = made->bottom,
         .transform = {{1, 0, 0, second}, {0, 1, 0, 0}, {0, 0, 1, 3}},
         .id = TB_RHI_RAY_MAX_ID - 1u,
         .mask = second_mask}};

    trace_instances(made, instances, 2, update, answers);
}

/* Each ray meets the instance in its way, by its id and at its distance, and
 * the rest meet nothing; an update moves an instance; and a mask hides one. */
void ray_tracer_check(tb_rhi_device *device, const void *code, size_t size)
{
    tracer made = open_tracer(device, code, size);
    answer answers[RAYS] = TB_ZERO;

    trace(&made, 4.0f, 0xFF, false, answers);
    TB_TEST_EXPECT_UINT(answers[0].instance, ==, 0);
    TB_TEST_EXPECT_UINT(answers[1].instance, ==, 41);
    TB_TEST_EXPECT_FLOAT_NEAR(answers[1].distance, 10.0f, 1e-4f);
    TB_TEST_EXPECT_UINT(answers[2].instance, ==, 0);
    TB_TEST_EXPECT_UINT(answers[4].instance, ==, TB_RHI_RAY_MAX_ID);
    TB_TEST_EXPECT_FLOAT_NEAR(answers[4].distance, 7.0f, 1e-4f);

    trace(&made, 6.0f, 0xFF, true, answers);
    TB_TEST_EXPECT_UINT(answers[1].instance, ==, 41);
    TB_TEST_EXPECT_UINT(answers[4].instance, ==, 0);
    TB_TEST_EXPECT_UINT(answers[6].instance, ==, TB_RHI_RAY_MAX_ID);

    /* The nearer of two in the way, and then the farther when a mask hides it. */
    trace(&made, 1.0f, 0xFF, false, answers);
    TB_TEST_EXPECT_UINT(answers[1].instance, ==, TB_RHI_RAY_MAX_ID);
    trace(&made, 1.0f, 0x02, false, answers);
    TB_TEST_EXPECT_UINT(answers[1].instance, ==, 41);
    close_tracer(&made);
}

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;

/* What was said of a frame, which is nothing of a correct one. */
typedef struct said
{
    size_t messages;
    char first[512];
} said;

static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text_length;
    if (record->level <= TB_LOG_INFO)
    {
        return true;
    }
    said *const heard = (said *)context;
    if (heard->messages == 0)
    {
        (void)tb_fmt_buffer(heard->first, sizeof(heard->first), "%s", text);
    }
    heard->messages++;
    return true;
}

static tb_shader_compiled compile_tracer(tb_arena *arena, tb_shader_target target, const char *name)
{
    tb_shader_compile_request request = TB_ZERO;
    tb_shader_compiled compiled = TB_ZERO;
    const tb_test_file *file = NULL;

    for (size_t index = 0; index < tb_rhi_hlsl_files_count; index++)
    {
        file = tb_str_equal(tb_rhi_hlsl_files[index].name, name) ? &tb_rhi_hlsl_files[index] : file;
    }
    TB_TEST_REQUIRE_POINTER(file, !=, NULL);
    const tb_shader_file source = {"/Engine/Private/Trace.hlsl", (const char *)file->bytes,
                                   file->length};
    request.source.path = source.path;
    request.source.files = &source;
    request.source.file_count = 1;
    request.entry_point = "MainCS";
    request.stage = TB_SHADER_STAGE_COMPUTE;
    request.target = target;
    const tb_shader_result result = tb_shader_compile(&request, arena, &compiled);
    TB_TEST_CONTEXT("%s",
                    compiled.diagnostic_count > 0 ? compiled.diagnostics[0].message : "compiled");
    TB_TEST_REQUIRE_INT(result, ==, TB_SHADER_OK);
    return compiled;
}

/* A query says of the hit it keeps what is true of it: where on the triangle, how far,
 * which way the triangle is wound, and the instance's transform both ways, which here
 * turns the triangle a quarter about Z and moves it 1 along X. It said the same of it as
 * a candidate. */
static void check_questions(tb_rhi_device *device, const void *code, size_t size)
{
    static const float expected[14] = {0.45f, 0.3f, 10.0f, 0, -1, 0,    1,
                                       1,     -1,   0,     0, 1,  0.1f, -0.2f};
    tracer made = open_tracer(device, code, size);
    tb_rhi_ray_instance instance = {.bottom = made.bottom,
                                    .transform = {{0, -1, 0, 1}, {1, 0, 0, 0}, {0, 0, 1, 0}},
                                    .id = 40,
                                    .mask = 0xFF,
                                    .cut_out = true};

    for (uint32_t front = 0; front < 2; front++)
    {
        union {
            float numbers[16];
            uint32_t words[16];
        } answers = TB_ZERO;

        instance.counter_clockwise = front == 1;
        trace_instances(&made, &instance, 1, false, &answers);
        for (size_t index = 0; index < 14; index++)
        {
            if (index != 3)
            {
                TB_TEST_CONTEXT("answer %zu", index);
                TB_TEST_EXPECT_FLOAT_NEAR(answers.numbers[index], expected[index], 1e-4f);
            }
        }
        TB_TEST_EXPECT_UINT(answers.words[3], ==, front);
        TB_TEST_EXPECT_UINT(answers.words[14], ==, 40);
        TB_TEST_EXPECT_FLOAT_NEAR(answers.numbers[15], 0.0f, 1e-3f);
    }
    close_tracer(&made);
}

void ray_tracer_check_backend(tb_rhi_backend backend, tb_shader_target target)
{
    const uint32_t needed = TB_RHI_FEATURE_RAY_QUERY | TB_RHI_FEATURE_BINDLESS;
    tb_rhi_device_options options = {.backend = backend, .validation = true};
    tb_rhi_device *device = NULL;
    tb_rhi_device_info info = TB_ZERO;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    said heard = {0};

    if (!tb_rhi_backend_implemented(backend))
    {
        TB_TEST_SKIP("%s is not built here", tb_rhi_backend_name(backend));
    }
    options.log = tb_engine_test_log("test.rays", hear, &heard);
    if (tb_rhi_device_create(&options, &device, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        TB_TEST_SKIP("no device: %s", error.message);
    }
    /* While devices are looked for, the driver of a GPU the machine lacks may
     * warn that it finds none. */
    heard = TB_LITERAL(said){0};
    tb_rhi_device_info_of(device, &info);
    if ((info.features & needed) != needed)
    {
        tb_rhi_device_destroy(device);
        (void)tb_log_shutdown();
        TB_TEST_SKIP("%s traces no rays here", info.adapter);
    }
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = compile_tracer(arena, target, "trace.hlsl");
    ray_tracer_check(device, compiled.code, compiled.code_size);
    compiled = compile_tracer(arena, target, "questions.hlsl");
    check_questions(device, compiled.code, compiled.code_size);
    tb_arena_destroy(arena);
    tb_rhi_device_destroy(device);
    (void)tb_log_shutdown();
    TB_TEST_CONTEXT("validation: %s", heard.first);
    TB_TEST_EXPECT_UINT(heard.messages, ==, 0);
}
