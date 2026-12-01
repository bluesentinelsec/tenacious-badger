/* Private to the POSIX adapters: what Linux and macOS do differently when a
 * child is spawned, which is only how it is kept from inheriting the
 * parent's descriptors beyond its three standard streams. */
#ifndef TB_POSIX_PROCESS_SPAWN_H
#define TB_POSIX_PROCESS_SPAWN_H

#include <spawn.h>
#include <stdbool.h>

/* Makes the child close every descriptor but 0, 1 and 2 as it starts, after
 * the file actions already added have given it those three. Returns false
 * when the system refuses. Both are required and initialized. */
bool tb_posix_spawn_close_others(posix_spawnattr_t *attributes,
                                 posix_spawn_file_actions_t *actions);

/* Adds a file action that keeps the parent's descriptor `descriptor`, one
 * of 0, 1 and 2, open in the child as it is. Returns false when the system
 * refuses. */
bool tb_posix_spawn_inherit(posix_spawn_file_actions_t *actions, int descriptor);

/* Adds a file action that makes the child start in `directory`. Returns
 * false when the system refuses. */
bool tb_posix_spawn_change_directory(posix_spawn_file_actions_t *actions, const char *directory);

#endif
