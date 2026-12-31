/* What Linux does when a child is spawned: glibc's posix_spawn file actions
 * close every descriptor from 3 on, and change the directory. */
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "../posix/process_spawn.h"

#include <stddef.h>

/* The first descriptor the child does not keep. */
#define TB_LINUX_FIRST_CLOSED 3

bool tb_posix_spawn_close_others(posix_spawnattr_t *attributes, posix_spawn_file_actions_t *actions)
{
    (void)attributes;
    return posix_spawn_file_actions_addclosefrom_np(actions, TB_LINUX_FIRST_CLOSED) == 0;
}

bool tb_posix_spawn_inherit(posix_spawn_file_actions_t *actions, int descriptor)
{
    /* Descriptors 0 to 2 stay open in the child unless an action closes them. */
    (void)actions;
    (void)descriptor;
    return true;
}

bool tb_posix_spawn_change_directory(posix_spawn_file_actions_t *actions, const char *directory)
{
    return posix_spawn_file_actions_addchdir_np(actions, directory) == 0;
}
