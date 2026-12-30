/* The registry of application profiles (badger/app.h). It begins with the
 * engine's six, and so names every front's driver: a program that makes a
 * registry carries every front, and one that names its profile directly
 * carries that profile's alone. */
#include "badger/app.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stddef.h>

#define TB_APP_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

struct tb_app_profiles
{
    const tb_app_profile **profiles;
    size_t count;
    size_t capacity;
};

tb_app_profiles *tb_app_profiles_create(void)
{
    const tb_app_profile *const engine[] = {tb_app_profile_desktop(), tb_app_profile_game(),
                                            tb_app_profile_web(),     tb_app_profile_mobile(),
                                            tb_app_profile_console(), tb_app_profile_console_gui()};
    tb_app_profiles *const profiles = (tb_app_profiles *)tb_calloc(1, sizeof(*profiles));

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
        profiles->profiles = (const tb_app_profile **)tb_realloc(
            profiles->profiles, profiles->capacity * sizeof(*profiles->profiles));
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
