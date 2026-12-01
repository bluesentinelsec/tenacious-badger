/* What macOS does when a child is spawned: POSIX_SPAWN_CLOEXEC_DEFAULT
 * closes every descriptor that no file action names, so the standard
 * streams the child shares with its parent are named with inherit actions;
 * and a file action changes the directory. */
#include "../posix/process_spawn.h"

#include <AvailabilityMacros.h>
#include <stddef.h>

/* macOS 26 adds the standard posix_spawn_file_actions_addchdir and
 * deprecates the _np form it replaces. A build whose minimum macOS is 26 or
 * later calls the standard form; an older minimum keeps the _np form, which
 * every macOS from 10.15 provides, so one binary runs on all of them. */
#define TB_MACOS_STANDARD_ADDCHDIR_VERSION 260000
#if MAC_OS_X_VERSION_MIN_REQUIRED >= TB_MACOS_STANDARD_ADDCHDIR_VERSION
#define TB_MACOS_HAS_STANDARD_ADDCHDIR 1
#else
#define TB_MACOS_HAS_STANDARD_ADDCHDIR 0
#endif

bool tb_posix_spawn_close_others(posix_spawnattr_t *attributes, posix_spawn_file_actions_t *actions)
{
    short flags = 0;

    (void)actions;
    if (posix_spawnattr_getflags(attributes, &flags) != 0)
    {
        return false;
    }
    return posix_spawnattr_setflags(attributes, (short)(flags | POSIX_SPAWN_CLOEXEC_DEFAULT)) == 0;
}

bool tb_posix_spawn_inherit(posix_spawn_file_actions_t *actions, int descriptor)
{
    return posix_spawn_file_actions_addinherit_np(actions, descriptor) == 0;
}

bool tb_posix_spawn_change_directory(posix_spawn_file_actions_t *actions, const char *directory)
{
#if TB_MACOS_HAS_STANDARD_ADDCHDIR
    return posix_spawn_file_actions_addchdir(actions, directory) == 0;
#else
    return posix_spawn_file_actions_addchdir_np(actions, directory) == 0;
#endif
}
