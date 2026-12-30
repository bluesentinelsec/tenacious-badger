/* The timestamps of the backends that keep them in queries, Direct3D 11 and
 * OpenGL, on whatever GPU the machine has: in order, in the ticks the device
 * names, of any list, and gone with the buffer they were for. */
#include "badger/platform.h"
#include "badger/rhi.h"

#include "badger/test.h"

enum
{
    SIDE = 1024,
    STAMPS = 5
};

typedef struct machine
{
    tb_rhi_device *device;
    tb_rhi_device_info info;
    tb_rhi_texture target;
    tb_rhi_buffer stamps;
} machine;

static tb_rhi_buffer make_stamps(tb_rhi_device *device)
{
    const tb_rhi_buffer_desc desc = {.size = STAMPS * sizeof(uint64_t),
                                     .memory = TB_RHI_MEMORY_READBACK};
    tb_rhi_buffer made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

static void open_machine(machine *opened, tb_rhi_backend backend)
{
    const tb_rhi_device_options options = {.backend = backend};
    const tb_rhi_texture_desc desc = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                      .width = SIDE,
                                      .height = SIDE,
                                      .usage = TB_RHI_TEXTURE_RENDER_TARGET};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (!tb_rhi_backend_implemented(backend))
    {
        TB_TEST_SKIP("this platform does not build the backend");
    }
    if (tb_rhi_device_create(&options, &opened->device, &error) != TB_RHI_OK)
    {
        TB_TEST_SKIP("no device: %s", error.message);
    }
    tb_rhi_device_info_of(opened->device, &opened->info);
    if ((opened->info.features & TB_RHI_FEATURE_TIMESTAMPS) == 0)
    {
        tb_rhi_device_destroy(opened->device);
        TB_TEST_SKIP("this driver has no timestamps");
    }
    TB_TEST_REQUIRE_UINT(opened->info.timestamp_frequency, >, 0);
    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(opened->device, &desc, &opened->target, NULL), ==,
                         TB_RHI_OK);
    opened->stamps = make_stamps(opened->device);
}

static void close_machine(machine *opened)
{
    tb_rhi_buffer_destroy(opened->device, opened->stamps);
    tb_rhi_texture_destroy(opened->device, opened->target);
    tb_rhi_device_destroy(opened->device);
}

static void stamp(const machine *opened, tb_rhi_command_list *list, uint32_t index)
{
    tb_rhi_cmd_timestamp(list, opened->stamps, index * sizeof(uint64_t));
}

/* A timestamp, a cleared pass with one in it, and one after. */
static tb_rhi_command_list *record(const machine *opened, uint32_t first, tb_rhi_state before)
{
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened->device);
    const tb_rhi_barrier barrier = {
        .texture = opened->target, .before = before, .after = TB_RHI_STATE_RENDER_TARGET};
    const tb_rhi_pass pass = {.colors[0] = {.texture = opened->target, .load = TB_RHI_LOAD_CLEAR},
                              .color_count = 1};

    if (before != TB_RHI_STATE_RENDER_TARGET)
    {
        tb_rhi_cmd_barriers(list, &barrier, 1);
    }
    stamp(opened, list, first);
    tb_rhi_cmd_begin_pass(list, &pass);
    stamp(opened, list, first + 1);
    tb_rhi_cmd_end_pass(list);
    return list;
}

static uint64_t submit(const machine *opened, tb_rhi_command_list *const *lists, size_t count)
{
    uint64_t submission = 0;

    TB_TEST_REQUIRE_UINT(tb_rhi_submit(opened->device, lists, count, &submission), ==, TB_RHI_OK);
    return submission;
}

/* Two lists of one submission, again and again: each round's times come after
 * one another and after the round before, and all of them took no longer than
 * the wait for them did. */
static void check_order(tb_rhi_backend backend)
{
    machine opened = {0};
    uint64_t first = 0;
    uint64_t last = 0;

    open_machine(&opened, backend);
    const uint64_t begun = tb_platform_clock_nanoseconds();
    for (int round = 0; round < 3; round++)
    {
        uint64_t ticks[STAMPS] = {0};
        tb_rhi_command_list *lists[2] = {0};

        lists[0] =
            record(&opened, 0, round == 0 ? TB_RHI_STATE_COMMON : TB_RHI_STATE_RENDER_TARGET);
        lists[1] = record(&opened, 2, TB_RHI_STATE_RENDER_TARGET);
        stamp(&opened, lists[1], 4);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait(opened.device, submit(&opened, lists, 2)), ==, TB_RHI_OK);
        tb_rhi_buffer_read(opened.device, opened.stamps, 0, ticks, sizeof(ticks));
        TB_TEST_CONTEXT("round %d", round);
        TB_TEST_EXPECT_UINT(ticks[0], >, 0);
        TB_TEST_EXPECT_UINT(ticks[0], >=, last);
        for (int index = 1; index < STAMPS; index++)
        {
            TB_TEST_EXPECT_UINT(ticks[index], >=, ticks[index - 1]);
        }
        first = round == 0 ? ticks[0] : first;
        last = ticks[STAMPS - 1];
    }
    const double waited = (double)(tb_platform_clock_nanoseconds() - begun) / 1e9;
    TB_TEST_EXPECT_UINT(last, >, first);
    TB_TEST_EXPECT_FLOAT((double)(last - first) / (double)opened.info.timestamp_frequency, <=,
                         waited);
    close_machine(&opened);
}

/* A buffer destroyed with timestamps on their way takes them along, and those
 * of another stay. */
static void check_destroyed(tb_rhi_backend backend)
{
    machine opened = {0};
    uint64_t ticks[STAMPS] = {0};
    tb_rhi_command_list *list = NULL;

    open_machine(&opened, backend);
    const tb_rhi_buffer other = make_stamps(opened.device);
    list = record(&opened, 0, TB_RHI_STATE_COMMON);
    tb_rhi_cmd_timestamp(list, other, 0);
    const uint64_t submission = submit(&opened, &list, 1);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(opened.device, submission), ==, TB_RHI_OK);
    tb_rhi_buffer_destroy(opened.device, opened.stamps);
    tb_rhi_buffer_read(opened.device, other, 0, ticks, sizeof(ticks));
    TB_TEST_EXPECT_UINT(ticks[0], >, 0);
    opened.stamps = other;
    close_machine(&opened);
}

TB_TEST(rhi_timestamps, d3d11_writes_them_in_order)
{
    check_order(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_timestamps, d3d11_forgets_a_destroyed_buffers)
{
    check_destroyed(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_timestamps, opengl_writes_them_in_order)
{
    check_order(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_timestamps, opengl_forgets_a_destroyed_buffers)
{
    check_destroyed(TB_RHI_BACKEND_OPENGL);
}
