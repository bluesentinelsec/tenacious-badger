/* A graphical program made from the library's primitives alone: it opens
 * the window system and a window, makes a renderer and a GUI, and runs a
 * loop of its own. There is no application runner here (badger/app.h) and
 * no host: every step the runner would take is written out, so that it is
 * seen what a program that structures itself needs.
 *
 *     window                       until the window is closed
 *     window --frames 3            three frames, then it leaves
 *     window --renderer opengl     on a backend by name; "null" draws nothing
 *     window --shader-library opengl
 *                                  say whether that backend's shader library
 *                                  is beside the program, and leave
 *
 * What it does is the counter (counter.h); this file is only its window.
 *
 * It leaves with 0 when it ran, 1 when something failed, and
 * EXIT_CANNOT_RUN_HERE where there is nothing to run it on: no window
 * system, as on a machine with no display, or a library built with no
 * fonts. */
#include "counter.h"

#include "badger/canvas.h"
#include "badger/cli.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/font_catalog.h"
#include "badger/gui.h"
#include "badger/platform.h"
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/shader_library.h"
#include "badger/str.h"
#include "badger/ui.h"
#include "badger/vfs.h"
#include "badger/viewport.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* What the program leaves with where it cannot run: what a test harness
 * takes for "skipped" (CTest's SKIP_RETURN_CODE, automake's 77). */
#define EXIT_CANNOT_RUN_HERE 77
#define WINDOW_WIDTH 480u
#define WINDOW_HEIGHT 320u
#define PATH_CAPACITY 4096
/* The camera's field of view, in radians. Nothing in 3D is drawn; a frame
 * still has a camera. */
#define FIELD_OF_VIEW 1.0f
#define NANOSECONDS_A_SECOND 1e9

/* Everything the program opened, in the order it opened it. */
typedef struct window_program
{
    tb_window_system *system;
    tb_window *window;
    tb_vfs *shader_files;
    tb_renderer *renderer;
    tb_font_catalog *catalog;
    tb_ui_fonts fonts;
    bool has_fonts;
    tb_gui *gui;
    counter counter;
} window_program;

/* The backend a name of `graphics.renderer` means: "auto", "d3d12", "null".
 * False for a name that is no backend's. */
static bool backend_of_name(const char *name, tb_rhi_backend *backend)
{
    for (int index = 0; index < (int)TB_RHI_BACKEND_COUNT; index++)
    {
        if (tb_str_equal(tb_rhi_backend_name((tb_rhi_backend)index), name))
        {
            *backend = (tb_rhi_backend)index;
            return true;
        }
    }
    return false;
}

/* The files the renderer finds its shader libraries in: the directory this
 * program is in, where the build put `Shaders/<backend>.tbsl`
 * (badger_target_shaders() in CMake). A program that has none still draws
 * wherever its backend compiles its shaders itself. */
static tb_vfs *open_shader_files(void)
{
    char directory[PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_vfs *const files = tb_vfs_create(NULL);

    if (tb_fs_get_location(TB_FS_EXECUTABLE, directory, sizeof(directory), &required) == TB_FS_OK)
    {
        (void)tb_vfs_mount_directory(files, "", 0, directory, 0);
    }
    return files;
}

/* Say whether a backend's shader library is where the renderer will look
 * for it, and whether it is whole. This needs no window and no device: it
 * is how the program's build is checked for having given it its shaders. */
static int check_shader_library(const char *backend)
{
    char name[64] = {0};
    const size_t length = tb_fmt_buffer(name, sizeof(name), "Shaders/%s.tbsl", backend);
    tb_vfs *const files = open_shader_files();
    tb_shader_library *library = NULL;
    const tb_shader_library_result result = tb_shader_library_load(files, name, length, &library);
    int status = EXIT_SUCCESS;

    if (result == TB_SHADER_LIBRARY_OK)
    {
        (void)tb_fmt_print("window: %s holds %zu shaders, compiled by %s\n", name,
                           tb_shader_library_count(library), tb_shader_library_compiler(library));
    }
    else
    {
        (void)tb_fmt_print_error("window: %s beside the program: %s\n", name,
                                 tb_shader_library_result_name(result));
        status = EXIT_FAILURE;
    }
    tb_shader_library_close(library);
    tb_vfs_destroy(files);
    return status;
}

/* Open the window, the renderer and the GUI. EXIT_SUCCESS, or why not. */
static int program_open(window_program *program, tb_rhi_backend backend)
{
    tb_window_error window_error = TB_WINDOW_ERROR_INIT;
    tb_rhi_error renderer_error = TB_RHI_ERROR_INIT;
    const tb_viewport_policy logical = TB_VIEWPORT_POLICY_LOGICAL;
    tb_ui_theme theme = tb_ui_theme_dark();
    tb_renderer_options options = {0};

    /* The GUI's text is drawn in the fonts the library carries. */
    program->catalog = tb_font_catalog_create(NULL);
    program->has_fonts = tb_ui_fonts_open(program->catalog, NULL, &program->fonts);
    if (!program->has_fonts)
    {
        (void)tb_fmt_print_error("window: this build of the library carries no fonts "
                                 "(TB_EMBED_FONTS=none), so its GUI has no text\n");
        return EXIT_CANNOT_RUN_HERE;
    }
    if (tb_window_system_open(NULL, &program->system, &window_error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("window: no window system here: %s\n", window_error.message);
        return EXIT_CANNOT_RUN_HERE;
    }
    if (tb_window_create(
            program->system,
            &(tb_window_options){.title = "Window", .width = WINDOW_WIDTH, .height = WINDOW_HEIGHT},
            &program->window, &window_error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("window: the window could not be made: %s\n",
                                 window_error.message);
        return EXIT_FAILURE;
    }
    program->shader_files = open_shader_files();
    options.window = program->window;
    options.device.backend = backend;
    options.vsync = true;
    options.shader_vfs = program->shader_files;
    if (tb_renderer_create(&options, &program->renderer, &renderer_error) != TB_RHI_OK)
    {
        (void)tb_fmt_print_error("window: no renderer: %s\n", renderer_error.message);
        return EXIT_FAILURE;
    }
    /* A tool's units are logical pixels: no design size to fit to the frame. */
    tb_renderer_set_viewport_policy(program->renderer, &logical, 0.0f);

    tb_ui_theme_set_fonts(&theme, &program->fonts);
    program->gui = tb_gui_create(&(tb_gui_options){.theme = &theme, .catalog = program->catalog});
    counter_build(&program->counter, program->gui);
    return EXIT_SUCCESS;
}

/* Close what was opened, the last first. Every step takes what was never
 * opened. */
static void program_close(window_program *program)
{
    if (program->gui != NULL && program->renderer != NULL)
    {
        /* The renderer drew the GUI's text: it lets go of the fonts before
         * they are closed. */
        tb_gui_forget_fonts(program->gui, program->renderer);
    }
    tb_gui_destroy(program->gui);
    if (program->has_fonts)
    {
        for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
        {
            if (program->fonts.fonts[font] != NULL && program->renderer != NULL)
            {
                tb_canvas_forget_font(program->renderer, program->fonts.fonts[font]);
            }
        }
        tb_ui_fonts_close(&program->fonts);
    }
    tb_renderer_destroy(program->renderer);
    tb_vfs_destroy(program->shader_files);
    tb_window_destroy(program->window);
    tb_window_system_close(program->system);
    tb_font_catalog_destroy(program->catalog);
}

/* One frame: the GUI laid out in the renderer's viewport and updated, then
 * drawn. False when the device was lost, which this program does not
 * recover from. */
static bool program_frame(window_program *program, double seconds)
{
    const tb_camera camera = tb_camera_perspective(FIELD_OF_VIEW);
    const tb_viewport viewport = tb_renderer_viewport(program->renderer);
    const tb_vec4 clear = tb_gui_theme(program->gui)->colors[TB_UI_COLOR_WINDOW];

    tb_gui_set_viewport(program->gui, &viewport);
    tb_gui_update(program->gui, seconds);
    /* A window that shows nothing, minimized, has no frame to draw. */
    if (!tb_renderer_begin_frame(program->renderer, &camera, clear))
    {
        return true;
    }
    tb_gui_draw(program->gui, program->renderer);
    tb_window_set_cursor(program->window, tb_gui_cursor(program->gui));
    return tb_renderer_end_frame(program->renderer) != TB_RHI_DEVICE_LOST;
}

/* The loop: the window's events to the GUI, then a frame, until the window
 * is closed or `frame_limit` frames were drawn; 0 is no limit. */
static int program_run(window_program *program, uint64_t frame_limit)
{
    uint64_t frames = 0;
    uint64_t before = tb_platform_clock_nanoseconds();

    for (;;)
    {
        tb_window_event event = {0};
        const uint64_t now = tb_platform_clock_nanoseconds();
        const double seconds = (double)(now - before) / NANOSECONDS_A_SECOND;

        before = now;
        while (tb_window_system_poll(program->system, &event))
        {
            if (event.type == TB_WINDOW_EVENT_CLOSE_REQUESTED)
            {
                return EXIT_SUCCESS;
            }
            tb_gui_feed_event(program->gui, &event);
        }
        if (!program_frame(program, seconds))
        {
            (void)tb_fmt_print_error("window: the graphics device was lost\n");
            return EXIT_FAILURE;
        }
        frames++;
        if (frame_limit > 0 && frames >= frame_limit)
        {
            return EXIT_SUCCESS;
        }
    }
}

int main(int count, char **arguments)
{
    int64_t frame_limit = 0;
    const char *renderer = "auto";
    const char *shader_library = NULL;
    const tb_cli_option options[] = {
        {.long_name = "frames",
         .name = "N",
         .integer = &frame_limit,
         .minimum = 0,
         .maximum = INT32_MAX,
         .help = "Leave after N frames; 0, the default, runs until the window is closed."},
        {.long_name = "renderer",
         .name = "NAME",
         .text = &renderer,
         .help = "The graphics backend: auto, d3d12, d3d11, vulkan, opengl, metal, or null, "
                 "which draws nothing."},
        {.long_name = "shader-library",
         .name = "NAME",
         .text = &shader_library,
         .help = "Say whether the shader library of a backend is beside the program, and "
                 "leave without opening a window."},
    };
    const tb_cli_command command = {.name = "window",
                                    .summary = "A window with a counter, from primitives alone.",
                                    .options = options,
                                    .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    tb_rhi_backend backend = TB_RHI_BACKEND_AUTOMATIC;
    window_program program = {0};
    int status = EXIT_SUCCESS;

    if (tb_cli_parse(&command, (size_t)count, (const char *const *)arguments, &outcome) !=
        TB_CLI_OK)
    {
        return tb_cli_finish(&outcome);
    }
    if (shader_library != NULL)
    {
        return check_shader_library(shader_library);
    }
    if (!backend_of_name(renderer, &backend))
    {
        (void)tb_fmt_print_error("window: there is no renderer named %s\n", renderer);
        return TB_CLI_EXIT_USAGE;
    }
    status = program_open(&program, backend);
    if (status == EXIT_SUCCESS)
    {
        status = program_run(&program, (uint64_t)frame_limit);
    }
    program_close(&program);
    return status;
}
