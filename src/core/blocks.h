/* Private to the engine: the memory of a subsystem that was given an
 * allocator. Not installed and not part of the public API.
 *
 * badger/allocator.h tells an allocator the size of every block it resizes
 * or releases, which obliges the owner of a block to know that size. A
 * subsystem with many blocks of its own (a GUI's widgets, their text and
 * their arrays; a scene's actors) keeps no such sizes: it is written
 * against badger/memory.h, whose blocks know their own. tb_blocks gives it
 * the calls of memory.h over the allocator it was created with:
 *
 * - With the engine's heap (no allocator given, or tb_allocator_heap()),
 *   each call here is the call of memory.h it is named after and nothing
 *   more, so a subsystem that was given no allocator pays nothing for being
 *   able to take one.
 * - With any other allocator, a block carries its size before it, in a
 *   header aligned for any object, as the blocks of a script state do. The
 *   allocator is asked for #TB_BLOCKS_HEADER bytes more than the subsystem
 *   asked for, at an alignment of #TB_BLOCKS_ALIGNMENT.
 *
 * A block from these functions is resized and released only by these
 * functions, with the same tb_blocks. Code that knows its sizes, or calls
 * a function that takes a `const tb_allocator *` (tb_str_dup(), a stream, a
 * font), uses `&blocks->allocator` and the functions of allocator.h
 * instead; the two kinds of block are never mixed.
 *
 * Every function fails as memory.h's does: a request that cannot be
 * supplied calls the memory failure handler and ends the process.
 *
 * Threading: as thread-safe as the allocator. A tb_blocks is a value that
 * is never written after tb_blocks_make(), so threads share one freely. */
#ifndef TB_CORE_BLOCKS_H
#define TB_CORE_BLOCKS_H

#include "badger/allocator.h"

#include <stdbool.h>
#include <stddef.h>

/* The alignment of every block of an allocator that is not the heap. */
#define TB_BLOCKS_ALIGNMENT 16u
/* The bytes before such a block that hold its size. */
#define TB_BLOCKS_HEADER 16u

/* Where a subsystem's memory comes from. Made once, by tb_blocks_make(),
 * when the subsystem is created, and kept in it. */
typedef struct tb_blocks
{
    tb_allocator allocator; /* resolved: never the absent one */
    bool sized;             /* blocks carry their size: the allocator is not the heap */
} tb_blocks;

/* The blocks of an allocator; NULL is the engine's heap. The allocator is
 * copied; what its context points to must outlive every block. */
tb_blocks tb_blocks_make(const tb_allocator *allocator);

/* tb_malloc(): `size` uninitialized bytes, aligned for any object; never
 * NULL. 0 is served as 1. */
void *tb_blocks_alloc(const tb_blocks *blocks, size_t size);

/* tb_calloc(): a zero-filled array; never NULL. */
void *tb_blocks_calloc(const tb_blocks *blocks, size_t count, size_t size);

/* tb_realloc(): the block resized, moved if necessary, its contents kept
 * up to the smaller size; `memory` may be NULL. Never NULL. */
void *tb_blocks_realloc(const tb_blocks *blocks, void *memory, size_t size);

/* tb_realloc_array(): as tb_blocks_realloc(), with `count * size` checked
 * for overflow. New elements are not initialized. */
void *tb_blocks_realloc_array(const tb_blocks *blocks, void *memory, size_t count, size_t size);

/* tb_free(): release a block of these functions; NULL is ignored. */
void tb_blocks_free(const tb_blocks *blocks, void *memory);

/* A copy of `length` bytes with a NUL after them; never NULL. `bytes` may
 * be NULL when `length` is 0. Released with tb_blocks_free(). */
char *tb_blocks_copy_text(const tb_blocks *blocks, const char *bytes, size_t length);

/* A copy of a NUL-terminated string; never NULL. `string` is required.
 * Released with tb_blocks_free(). */
char *tb_blocks_copy_string(const tb_blocks *blocks, const char *string);

/* One zero-filled object of a type whose all-zero representation is a
 * valid state. Released with tb_blocks_free(). */
#define TB_BLOCKS_NEW(blocks, type) ((type *)tb_blocks_calloc((blocks), 1, sizeof(type)))

#endif
