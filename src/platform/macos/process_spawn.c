/* What macOS does when a child is spawned: POSIX_SPAWN_CLOEXEC_DEFAULT
 * closes every descriptor that no file action names, so the standard
 * streams the child shares with its parent are named with inherit actions;
 * and a file action changes the directory. */
#include "../posix/process_spawn.h"

#include <stddef.h>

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
    return posix_spawn_file_actions_addchdir_np(actions, directory) == 0;
}
