/* What the D3D12 backend has of its own, on WARP: what it says of itself, its swap chains
 * and the hook in front of them, that `graphics.renderer` and `auto` choose it, and that
 * Metal is not implemented on Windows. What it does as every backend does is in
 * rhi_draw_test.c. */
#include "badger/engine_settings.h"
#include "badger/fatal.h"
#include "badger/log.h"
#include "badger/rhi.h"
#include "badger/rhi_native.h"
#include "badger/str.h"
#include "badger/window.h"
#include "engine_test.h"
#include "rhi_rig.h"

#include "badger/test.h"

#include <string.h>

TB_TEST(rhi_d3d12, warp_describes_itself)
{
    rig opened = {0};

    rig_open(&opened, TB_RHI_BACKEND_D3D12);
    TB_TEST_EXPECT_UINT(opened.info.backend, ==, TB_RHI_BACKEND_D3D12);
    TB_TEST_EXPECT(opened.info.software);
    TB_TEST_EXPECT(!opened.info.integrated); /* no GPU at all */
    TB_TEST_EXPECT(opened.info.adapter[0] != '\0');
    TB_TEST_EXPECT_UINT(opened.info.shader_model, >=, 60);
    TB_TEST_EXPECT_UINT(opened.info.max_texture_size, ==, 16384);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_TIMESTAMPS) != 0);
    rig_close(&opened);
}

/* A swap chain on a window clears and presents its images, with and
 * without vsync, and resizes. */
TB_TEST(rhi_d3d12, a_swap_chain_presents)
{
    static const float colors[3][4] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    rig opened = {0};
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_rhi_swap_chain *chain = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_texture_desc desc = TB_ZERO;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(tb_window_create(system,
                                          TB_TEMPORARY(tb_window_options, .title = "d3d12",
                                                       .width = 320, .height = 180),
                                          &window, NULL),
                         ==, TB_WINDOW_OK);
    rig_open(&opened, TB_RHI_BACKEND_D3D12);
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(
                             opened.device, window,
                             TB_TEMPORARY(tb_rhi_swap_chain_desc, .vsync = false), &chain, &error),
                         ==, TB_RHI_OK);
    for (int frame = 0; frame < 6; frame++)
    {
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
        const tb_rhi_texture image = tb_rhi_swap_chain_current(chain);
        tb_rhi_pass pass = {.color_count = 1};
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = image,
                                              .before = TB_RHI_STATE_PRESENT,
                                              .after = TB_RHI_STATE_RENDER_TARGET));
        pass.colors[0] =
            TB_LITERAL(tb_rhi_color_target){.texture = image, .load = TB_RHI_LOAD_CLEAR};
        memcpy(pass.colors[0].clear, colors[frame % 3], sizeof(colors[0]));
        tb_rhi_cmd_begin_pass(list, &pass);
        tb_rhi_cmd_end_pass(list);
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = image,
                                              .before = TB_RHI_STATE_RENDER_TARGET,
                                              .after = TB_RHI_STATE_PRESENT));
        TB_TEST_EXPECT_UINT(tb_rhi_submit(opened.device, &list, 1, TB_TEMPORARY_ZERO(uint64_t)), ==,
                            TB_RHI_OK);
        TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        if (frame == 2)
        {
            TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_resize(chain, 200, 100, true, &error), ==,
                                 TB_RHI_OK);
            tb_rhi_texture_desc_of(opened.device, tb_rhi_swap_chain_current(chain), &desc);
            TB_TEST_EXPECT_UINT(desc.width, ==, 200);
            TB_TEST_EXPECT_UINT(desc.height, ==, 100);
        }
    }
    tb_rhi_swap_chain_destroy(chain);
    rig_close(&opened);
    tb_window_destroy(window);
    tb_window_system_close(system);
}

/* Stands in for a vendor's library in front of the swap chains. */
typedef struct standing
{
    int makers;
    int attached;
    int detached;
} standing;

static void stand_in_for_maker(void *user, void **factory)
{
    TB_TEST_EXPECT(*factory != NULL);
    ((standing *)user)->makers++;
}

static void stand_in(void *user, void **swap_chain)
{
    TB_TEST_EXPECT(*swap_chain != NULL);
    ((standing *)user)->attached++;
}

static void step_aside(void *user, void **swap_chain)
{
    TB_TEST_EXPECT(*swap_chain != NULL);
    ((standing *)user)->detached++;
}

/* A hook is given each swap chain once, those that live when it is set and
 * those made after, and gives each back once: as it goes, or as the hook is
 * taken away. It is given what makes a chain before each made after. */
TB_TEST(rhi_d3d12, a_hook_stands_in_front_of_each_swap_chain)
{
    rig opened = {0};
    tb_window_system *system = NULL;
    tb_window *windows[2] = {0};
    tb_rhi_swap_chain *chains[2] = {0};
    tb_rhi_native_device native = {0};
    standing hooked = {0};
    const tb_rhi_swap_chain_hook hook = {
        .make = stand_in_for_maker, .attach = stand_in, .detach = step_aside, .user = &hooked};

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    rig_open(&opened, TB_RHI_BACKEND_D3D12);
    TB_TEST_REQUIRE(tb_rhi_native_device_of(opened.device, &native));
    TB_TEST_EXPECT(native.device != NULL && native.queue != NULL);
    for (int index = 0; index < 2; index++)
    {
        TB_TEST_REQUIRE_UINT(tb_window_create(system,
                                              TB_TEMPORARY(tb_window_options, .title = "hooked",
                                                           .width = 64, .height = 64),
                                              &windows[index], NULL),
                             ==, TB_WINDOW_OK);
        TB_TEST_REQUIRE_UINT(
            tb_rhi_swap_chain_create(opened.device, windows[index],
                                     TB_TEMPORARY(tb_rhi_swap_chain_desc, .vsync = false),
                                     &chains[index], NULL),
            ==, TB_RHI_OK);
        if (index == 0)
        {
            TB_TEST_REQUIRE(tb_rhi_device_hook_swap_chains(opened.device, &hook));
        }
        TB_TEST_EXPECT_INT(hooked.attached, ==, index + 1);
        TB_TEST_EXPECT_INT(hooked.makers, ==, index);
    }
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chains[0]), ==, TB_RHI_OK);
    tb_rhi_swap_chain_destroy(chains[0]);
    TB_TEST_EXPECT_INT(hooked.detached, ==, 1);
    TB_TEST_REQUIRE(tb_rhi_device_hook_swap_chains(opened.device, NULL));
    TB_TEST_EXPECT_INT(hooked.detached, ==, 2);
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chains[1]), ==, TB_RHI_OK);
    tb_rhi_swap_chain_destroy(chains[1]);
    TB_TEST_EXPECT_INT(hooked.detached, ==, 2);
    rig_close(&opened);
    tb_window_destroy(windows[0]);
    tb_window_destroy(windows[1]);
    tb_window_system_close(system);
}

/* ------------------------------------------------------------------------- */

/* The first record the log heard. */
typedef struct first_record
{
    char text[256];
} first_record;

static bool remember_first(void *context, const tb_log_record *record, const char *text,
                           size_t text_length)
{
    (void)text;
    (void)text_length;
    first_record *const first = (first_record *)context;
    const size_t length =
        record->length < sizeof(first->text) - 1 ? record->length : sizeof(first->text) - 1;

    if (first->text[0] == '\0')
    {
        memcpy(first->text, record->message, length);
        first->text[length] = '\0';
    }
    return true;
}

/* A device on WARP as the `graphics.renderer` setting chooses it, with the
 * log's record of the choice; a skipped case where there is no WARP. */
static tb_rhi_device *open_chosen(const char *renderer, first_record *first)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};
    tb_log *const log = tb_engine_test_log("test.d3d12_chosen", remember_first, first);
    tb_rhi_device_options options = {.adapter = TB_RHI_ADAPTER_SOFTWARE};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device *device = NULL;
    tb_rhi_result result = TB_RHI_OK;

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_REQUIRE_UINT(tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "graphics.renderer", renderer, NULL),
                         ==, TB_SETTING_OK);
    tb_engine_settings_device_options(&engine, &options);
    tb_settings_destroy(settings);
    /* The first record of INFO or above, which says what was chosen. */
    TB_TEST_REQUIRE_UINT(tb_log_set_level(log, TB_LOG_INFO), ==, TB_LOG_OK);
    options.log = log;
    result = tb_rhi_device_create(&options, &device, &error);
    (void)tb_log_shutdown();
    if (result != TB_RHI_OK)
    {
        TB_TEST_SKIP("no WARP device: %s", error.message);
    }
    return device;
}

/* `auto` takes D3D12 first on Windows, and says so. */
TB_TEST(rhi_d3d12, auto_chooses_d3d12_on_windows)
{
    first_record first = {0};
    tb_rhi_device *const device = open_chosen("auto", &first);
    tb_rhi_device_info info = TB_ZERO;

    tb_rhi_device_info_of(device, &info);
    TB_TEST_EXPECT_UINT(info.backend, ==, TB_RHI_BACKEND_D3D12);
    TB_TEST_EXPECT(tb_str_starts_with(first.text, "using d3d12 on "));
    TB_TEST_EXPECT(tb_str_find(first.text, 0, TB_STR_END, ", as graphics.renderer auto chose") !=
                   TB_STR_NOT_FOUND);
    tb_rhi_device_destroy(device);
}

/* `graphics.renderer=d3d12` makes a D3D12 device. */
TB_TEST(rhi_d3d12, the_renderer_setting_names_d3d12)
{
    first_record first = {0};
    tb_rhi_device *const device = open_chosen("d3d12", &first);
    tb_rhi_device_info info = TB_ZERO;

    tb_rhi_device_info_of(device, &info);
    TB_TEST_EXPECT_UINT(info.backend, ==, TB_RHI_BACKEND_D3D12);
    TB_TEST_EXPECT(tb_str_find(first.text, 0, TB_STR_END, ", as graphics.renderer d3d12 chose") !=
                   TB_STR_NOT_FOUND);
    tb_rhi_device_destroy(device);
}

/* A fatal condition, as a trap the case can expect. */
static void trap_fatal(const tb_fatal_report *report, void *context)
{
    (void)context;
    tb_test_trap(__FILE__, __LINE__, report->message);
}

static void create_metal(void *context)
{
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_METAL};
    tb_rhi_device *device = NULL;

    (void)context;
    (void)tb_rhi_device_create(&options, &device, NULL);
    tb_rhi_device_destroy(device);
}

/* Metal, which Windows never builds, is "not implemented" there. */
TB_TEST(rhi_d3d12, metal_is_not_implemented_on_windows)
{
    tb_fatal_set_handler(trap_fatal, NULL);
    TB_TEST_EXPECT_TRAP(create_metal, NULL,
                        "the metal backend is not implemented on Windows, which does not build "
                        "it; set graphics.renderer to auto, or run with --renderer=auto");
    tb_fatal_set_handler(NULL, NULL);
}
