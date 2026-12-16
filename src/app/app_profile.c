/* Application profiles, the primitive layer of badger/app.h: the engine's
 * six as plain data, a registry of them, and whether a platform runs one.
 * Nothing here opens anything. */
#include "badger/app.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stddef.h>

#define TB_APP_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

static const char *const tb_app_front_names[TB_APP_FRONT_COUNT] = {"none", "window", "terminal"};

/* A desktop tool: a window the player sizes, laid out in logical pixels
 * over the whole of it, as an editor is, and used with the mouse first. */
static const tb_app_profile tb_app_desktop = {
    .name = "desktop",
    .title = "Desktop application",
    .summary = "A GUI application for a desktop: a tool, an editor.",
    .version = 1,
    .front = TB_APP_FRONT_WINDOW,
    .host = TB_APP_HOST_DESKTOP,
    .window_mode = TB_WINDOW_MODE_WINDOWED,
    .window_width = 1280,
    .window_height = 800,
    .policy = TB_VIEWPORT_POLICY_LOGICAL,
    .orientations = TB_ORIENTATION_ANY,
    .input = TB_APP_INPUT_POINTER,
    .look = TB_GUI_DEFAULT_LOOK,
    .appearance = TB_GUI_APPEARANCE_LIGHT};

/* A game: the whole display without changing its mode, as shipped games
 * open; menus designed at 1080p that fill a display of any shape; walked
 * by a gamepad or the keys alone; dark, as games' menus are. */
static const tb_app_profile tb_app_game = {
    .name = "game",
    .title = "Game",
    .summary = "A video game, or a multi-media application heavy on the system.",
    .version = 1,
    .front = TB_APP_FRONT_WINDOW,
    .host = TB_APP_HOST_DESKTOP,
    .window_mode = TB_WINDOW_MODE_BORDERLESS,
    .window_width = 1280,
    .window_height = 720,
    .policy = TB_VIEWPORT_POLICY_INIT,
    .orientations = TB_ORIENTATION_ANY,
    .input = TB_APP_INPUT_FOCUS,
    .look = TB_GUI_DEFAULT_LOOK,
    .appearance = TB_GUI_APPEARANCE_DARK};

/* A page's canvas: a design the page's size is fitted to, shown more of
 * where the page is another shape, as a responsive page is. */
static const tb_app_profile tb_app_web = {.name = "web",
                                          .title = "Web application",
                                          .summary = "A GUI in a browser's page.",
                                          .version = 1,
                                          .front = TB_APP_FRONT_WINDOW,
                                          .host = TB_APP_HOST_BROWSER,
                                          .window_mode = TB_WINDOW_MODE_WINDOWED,
                                          .window_width = 1280,
                                          .window_height = 720,
                                          .policy = {.design_width = 1280u,
                                                     .design_height = 720u,
                                                     .aspect = TB_VIEWPORT_ASPECT_EXPAND,
                                                     .scale_mode = TB_VIEWPORT_SCALE_FRACTIONAL,
                                                     .render_mode = TB_VIEWPORT_RENDER_CANVAS,
                                                     .scale = 1.0f,
                                                     .bar_color = {0.0f, 0.0f, 0.0f, 1.0f}},
                                          .orientations = TB_ORIENTATION_ANY,
                                          .input = TB_APP_INPUT_POINTER,
                                          .look = TB_GUI_DEFAULT_LOOK,
                                          .appearance = TB_GUI_APPEARANCE_LIGHT};

/* A phone: the whole screen; designed in portrait, as most applications
 * for phones are, its width kept so that a taller phone shows more; and
 * held to portrait unless the application permits landscape too.
 *
 * Its design is in points, not in the screen's pixels: 390 by 844, a
 * phone's size as iOS counts it in points and Android in
 * density-independent pixels, which are 360 to 430 across. A control's size
 * in units is then its size under a finger, a label of 16 units is read as
 * one of 16 points is, and the screen's density, two or three pixels a
 * point, is the viewport's scale. A design of the screen's pixels would
 * draw every control a third of the size it is meant to be. */
static const tb_app_profile tb_app_mobile = {.name = "mobile",
                                             .title = "Mobile application",
                                             .summary = "A GUI on a phone or a tablet.",
                                             .version = 1,
                                             .front = TB_APP_FRONT_WINDOW,
                                             .host = TB_APP_HOST_MOBILE,
                                             .window_mode = TB_WINDOW_MODE_FULLSCREEN,
                                             .policy = {.design_width = 390u,
                                                        .design_height = 844u,
                                                        .aspect = TB_VIEWPORT_ASPECT_KEEP_WIDTH,
                                                        .scale_mode = TB_VIEWPORT_SCALE_FRACTIONAL,
                                                        .render_mode = TB_VIEWPORT_RENDER_CANVAS,
                                                        .scale = 1.0f,
                                                        .bar_color = {0.0f, 0.0f, 0.0f, 1.0f}},
                                             .orientations = TB_ORIENTATION_PORTRAIT,
                                             .input = TB_APP_INPUT_TOUCH,
                                             .look = TB_GUI_DEFAULT_LOOK,
                                             .appearance = TB_GUI_APPEARANCE_LIGHT};

static const tb_app_profile tb_app_console = {
    .name = "console",
    .title = "Console program",
    .summary = "A command-line program or a daemon: arguments, streams and an exit code.",
    .version = 1,
    .front = TB_APP_FRONT_NONE,
    .host = TB_APP_HOST_DESKTOP,
    .input = TB_APP_INPUT_KEYS};

static const tb_app_profile tb_app_console_gui = {
    .name = "console_gui",
    .title = "Console GUI",
    .summary = "A GUI of cells in a terminal, as curses makes.",
    .version = 1,
    .front = TB_APP_FRONT_TERMINAL,
    .host = TB_APP_HOST_DESKTOP,
    .input = TB_APP_INPUT_KEYS};

const tb_app_profile *tb_app_profile_desktop(void)
{
    return &tb_app_desktop;
}

const tb_app_profile *tb_app_profile_game(void)
{
    return &tb_app_game;
}

const tb_app_profile *tb_app_profile_web(void)
{
    return &tb_app_web;
}

const tb_app_profile *tb_app_profile_mobile(void)
{
    return &tb_app_mobile;
}

const tb_app_profile *tb_app_profile_console(void)
{
    return &tb_app_console;
}

const tb_app_profile *tb_app_profile_console_gui(void)
{
    return &tb_app_console_gui;
}

tb_app_profile_state tb_app_profile_status(const tb_app_profile *profile, char *why,
                                           size_t capacity)
{
    TB_ASSERT(profile != NULL);
    TB_ASSERT(why != NULL || capacity == 0);
    if (capacity > 0)
    {
        why[0] = '\0';
    }
    /* The build stops on every platform but the desktops, so a profile of
     * a desktop runs wherever this is compiled; no platform of a browser's
     * or a phone's is written. */
    if (profile->host == TB_APP_HOST_DESKTOP)
    {
        return TB_APP_PROFILE_IMPLEMENTED;
    }
    if (capacity > 0)
    {
        (void)tb_fmt_buffer(why, capacity,
                            "the \"%s\" profile is not implemented: nothing runs a program %s "
                            "yet; run it with simulate, or with the desktop profile",
                            profile->name != NULL ? profile->name : "",
                            profile->host == TB_APP_HOST_BROWSER ? "in a browser"
                                                                 : "on a mobile device");
    }
    return TB_APP_PROFILE_NOT_IMPLEMENTED;
}

const char *tb_app_front_name(tb_app_front front)
{
    return (size_t)front < TB_APP_FRONT_COUNT ? tb_app_front_names[front] : "unknown";
}

/* ---------------------------------------------------------------------------
 * The registry.
 * ------------------------------------------------------------------------- */

struct tb_app_profiles
{
    const tb_app_profile **profiles;
    size_t count;
    size_t capacity;
};

tb_app_profiles *tb_app_profiles_create(void)
{
    const tb_app_profile *const engine[] = {&tb_app_desktop, &tb_app_game,    &tb_app_web,
                                            &tb_app_mobile,  &tb_app_console, &tb_app_console_gui};
    tb_app_profiles *const profiles = tb_calloc(1, sizeof(*profiles));

    for (size_t index = 0; index < TB_APP_COUNT_OF(engine); index++)
    {
        const bool added = tb_app_profiles_add(profiles, engine[index]);
        TB_ASSERT(added);
        (void)added;
    }
    return profiles;
}

void tb_app_profiles_destroy(tb_app_profiles *profiles)
{
    if (profiles == NULL)
    {
        return;
    }
    tb_free(profiles->profiles);
    tb_free(profiles);
}

/* A profile's place in a registry, by its name; the count when none has it. */
static size_t tb_app_profiles_index(const tb_app_profiles *profiles, const char *name)
{
    for (size_t index = 0; index < profiles->count; index++)
    {
        if (tb_str_equal(profiles->profiles[index]->name, name))
        {
            return index;
        }
    }
    return profiles->count;
}

bool tb_app_profiles_add(tb_app_profiles *profiles, const tb_app_profile *profile)
{
    TB_ASSERT(profiles != NULL);
    TB_ASSERT(profile != NULL && profile->name != NULL);
    if (tb_app_profiles_index(profiles, profile->name) != profiles->count)
    {
        return false;
    }
    if (profiles->count == profiles->capacity)
    {
        profiles->capacity = profiles->capacity > 0 ? profiles->capacity * 2 : 8;
        profiles->profiles =
            tb_realloc(profiles->profiles, profiles->capacity * sizeof(*profiles->profiles));
    }
    profiles->profiles[profiles->count] = profile;
    profiles->count++;
    return true;
}

bool tb_app_profiles_remove(tb_app_profiles *profiles, const char *name)
{
    TB_ASSERT(profiles != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = tb_app_profiles_index(profiles, name);

    if (index == profiles->count)
    {
        return false;
    }
    /* The others keep their order. */
    for (size_t at = index; at + 1 < profiles->count; at++)
    {
        profiles->profiles[at] = profiles->profiles[at + 1];
    }
    profiles->count--;
    return true;
}

const tb_app_profile *tb_app_profiles_find(const tb_app_profiles *profiles, const char *name)
{
    TB_ASSERT(profiles != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = tb_app_profiles_index(profiles, name);

    return index < profiles->count ? profiles->profiles[index] : NULL;
}

size_t tb_app_profiles_count(const tb_app_profiles *profiles)
{
    TB_ASSERT(profiles != NULL);
    return profiles->count;
}

const tb_app_profile *tb_app_profiles_at(const tb_app_profiles *profiles, size_t index)
{
    TB_ASSERT(profiles != NULL);
    return index < profiles->count ? profiles->profiles[index] : NULL;
}
