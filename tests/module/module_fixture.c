/* A native module for the tests of badger/module.h, built twice from this
 * one source by badger_add_module(): linked into the test program, and as a
 * shared library the test program loads. It adds an application profile to
 * the registry its host lends it, and counts its loads where the host
 * gives it a counter. A counter below zero is the host saying that it still
 * uses the module: it then refuses to unload. */
#include "badger/app.h"
#include "badger/fmt.h"
#include "badger/module.h"

#include <stddef.h>

/* A kiosk's: a game's defaults, in portrait. */
/* Its driver is named when the module is loaded. */
static tb_app_profile fixture_profile = {.name = "fixture_kiosk",
                                         .title = "Kiosk",
                                         .summary = "A profile that a module adds.",
                                         .version = 3,
                                         .front = TB_APP_FRONT_WINDOW,
                                         .host = TB_APP_HOST_DESKTOP,
                                         .window_mode = TB_WINDOW_MODE_BORDERLESS,
                                         .policy = {.design_width = 1080u,
                                                    .design_height = 1920u,
                                                    .aspect = TB_VIEWPORT_ASPECT_KEEP,
                                                    .scale_mode = TB_VIEWPORT_SCALE_FRACTIONAL,
                                                    .render_mode = TB_VIEWPORT_RENDER_CANVAS,
                                                    .scale = 1.0f,
                                                    .bar_color = {0.0f, 0.0f, 0.0f, 1.0f}},
                                         .orientations = TB_ORIENTATION_PORTRAIT,
                                         .input = TB_APP_INPUT_TOUCH};

static bool fixture_load(tb_module_host *host, char *error, size_t capacity)
{
    if (host->profiles == NULL)
    {
        (void)tb_fmt_buffer(error, capacity, "it adds a profile, and was lent no registry of them");
        return false;
    }
    fixture_profile.driver = tb_app_front_window();
    if (!tb_app_profiles_add(host->profiles, &fixture_profile))
    {
        (void)tb_fmt_buffer(error, capacity, "a profile named %s is registered already",
                            fixture_profile.name);
        return false;
    }
    if (host->user != NULL)
    {
        int *const loads = (int *)host->user;
        (*loads)++;
    }
    return true;
}

static bool fixture_unload(tb_module_host *host, char *error, size_t capacity)
{
    int *const loads = (int *)host->user;

    if (loads != NULL && *loads < 0)
    {
        (void)tb_fmt_buffer(error, capacity, "its host still uses its profile");
        return false;
    }
    (void)tb_app_profiles_remove(host->profiles, fixture_profile.name);
    if (loads != NULL)
    {
        (*loads)--;
    }
    return true;
}

TB_MODULE_DEFINE(fixture, "badger.test/fixture", "1.2.0", fixture_load, fixture_unload)
