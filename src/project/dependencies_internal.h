/* Private to the dependencies module (badger/dependencies.h): what its
 * sources share. */
#ifndef TB_DEPENDENCIES_INTERNAL_H
#define TB_DEPENDENCIES_INTERNAL_H

#include "badger/arena.h"
#include "badger/dependencies.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

/* Elements of an array. */
#define TB_DEPENDENCIES_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Bytes of the arenas the module's objects keep their strings in. */
#define TB_DEPENDENCIES_ARENA_CHUNK 4096u

/* The most bytes of a file the module reads whole: a manifest, a lock, or a
 * file of a package being hashed. */
#define TB_DEPENDENCIES_FILE_LIMIT ((size_t)1 << 30)

/* Writes a message when there is a buffer for it, and returns `result`, so
 * that a failure is said and returned in one statement. */
tb_dependencies_result tb_dependencies_say(tb_dependencies_result result, char *message,
                                           size_t capacity, const char *format, ...);

/* A copy of `text` in `arena`, terminated; "" for NULL. */
const char *tb_dependencies_keep(tb_arena *arena, const char *text);

/* `first/second` into `buffer`; false when it does not fit. */
bool tb_dependencies_join(char *buffer, size_t capacity, const char *first, const char *second);

/* The directory that holds `path`, everything before its last `/` or `\`,
 * into `buffer`; false when it has none or it does not fit. */
bool tb_dependencies_parent(const char *path, char *buffer, size_t capacity);

/* Whether a path names something, of any kind. */
bool tb_dependencies_exists(const char *path);

/* Removes a directory and everything in it, making read-only files writable
 * first: what the cache removes when a race is lost or a fill fails. */
void tb_dependencies_remove_tree(const char *path);

/* The platform a selection follows, the host's resolved. */
tb_dependency_scope tb_dependencies_platform_scope(tb_dependency_platform platform);

#endif
