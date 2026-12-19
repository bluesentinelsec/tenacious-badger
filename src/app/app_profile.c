/* Application profiles, the primitive layer of badger/app.h: whether a
 * platform runs one, and a front's name. Nothing here opens anything, and
 * nothing here names a profile: each of the engine's is defined beside the
 * driver of its front (app_none.c, app_terminal.c, app_window.c), and the
 * registry that holds all six is a source of its own (app_profiles.c), so
 * that a program carries only the fronts of the profiles it names. */
#include "badger/app.h"

#include "badger/assert.h"
#include "badger/fmt.h"

#include <stddef.h>

static const char *const tb_app_front_names[TB_APP_FRONT_COUNT] = {"none", "window", "terminal"};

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
