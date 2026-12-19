/* What the clipboards of X11 and Wayland share, where content stays with the
 * program that offered it: the store of what this program offers, the
 * names text goes by, the conversion of the oldest of them, and the
 * assembly of content that arrives in parts. Standard C on the foundation
 * modules, with no display, so that it is tested on every platform. */
#ifndef TB_PLATFORM_SHARED_CLIPBOARD_TRANSFER_H
#define TB_PLATFORM_SHARED_CLIPBOARD_TRANSFER_H

#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>

/* ---------------------------------------------------------------------------
 * Targets: the names a format is asked for by. X11 calls them targets and
 * Wayland MIME types; text has several, the others one, their own.
 * ------------------------------------------------------------------------- */

/* How many names text has, and each, the best first: "UTF8_STRING",
 * "text/plain;charset=utf-8", "text/plain", "STRING", "TEXT". */
size_t tb_clipboard_text_target_count(void);
const char *tb_clipboard_text_target(size_t index);

/* Whether a target is one of text's. */
bool tb_clipboard_target_is_text(const char *target);

/* Whether a target's bytes are Latin-1, as "STRING" is by ICCCM, and not
 * UTF-8. */
bool tb_clipboard_target_is_latin1(const char *target);

/* Of the targets a clipboard's holder offers, the one to ask for a format
 * by: for text the best of its names that is offered, for any other format
 * its own name. SIZE_MAX when none is offered. */
size_t tb_clipboard_choose_target(const char *format, const char *const *offered, size_t count);

/* Latin-1 as UTF-8, and UTF-8 as Latin-1 with '?' for what Latin-1 lacks:
 * new memory from tb_malloc(), with a NUL after it that `converted` does
 * not count. */
char *tb_clipboard_latin1_to_utf8(const void *bytes, size_t length, size_t *converted);
char *tb_clipboard_utf8_to_latin1(const char *text, size_t length, size_t *converted);

/* ---------------------------------------------------------------------------
 * The store: what this program offers, kept for as long as it is offered.
 * ------------------------------------------------------------------------- */

typedef struct tb_clipboard_stored
{
    char *format; /* The heap's. */
    void *bytes;  /* The heap's, with a NUL after them. */
    size_t length;
} tb_clipboard_stored;

/* Zero-initialize it for a store of nothing. */
typedef struct tb_clipboard_store
{
    tb_clipboard_stored *items; /* The heap's. */
    size_t count;
} tb_clipboard_store;

/* Keep copies of the items in place of what the store held; none empties
 * it. */
void tb_clipboard_store_set(tb_clipboard_store *store, const tb_clipboard_item *items,
                            size_t count);

/* Release what the store holds. */
void tb_clipboard_store_clear(tb_clipboard_store *store);

/* The stored item a target asks for: any of text's names finds the text.
 * NULL when the store holds none. */
const tb_clipboard_stored *tb_clipboard_store_find(const tb_clipboard_store *store,
                                                   const char *target);

/* What the store answers for a format, as the clipboard's own functions
 * do: OK, NO_FORMAT, or EMPTY. */
tb_clipboard_result tb_clipboard_store_query(const tb_clipboard_store *store, const char *format);

/* A copy of a stored format, as tb_clipboard_read() gives it. */
tb_clipboard_result tb_clipboard_store_read(const tb_clipboard_store *store, const char *format,
                                            void **bytes, size_t *length);

/* A copy of what a target is answered with: the stored bytes, as Latin-1
 * for the target that is. New memory from tb_malloc(); NULL when the store
 * holds nothing for the target. */
void *tb_clipboard_store_serve(const tb_clipboard_store *store, const char *target, size_t *length);

/* ---------------------------------------------------------------------------
 * Content that arrives from another program, whole or in parts: an X11
 * property, or one sent incrementally (INCR), and what a Wayland pipe
 * carries.
 * ------------------------------------------------------------------------- */

/* The most a transfer may bring: more is refused as too large. */
#define TB_CLIPBOARD_TRANSFER_LIMIT ((size_t)1 << 30)

typedef enum tb_clipboard_incoming_state
{
    TB_CLIPBOARD_INCOMING_WAITING, /* Asked for; the holder has not answered. */
    TB_CLIPBOARD_INCOMING_PARTS,   /* The holder sends it in parts; more to come. */
    TB_CLIPBOARD_INCOMING_DONE,    /* All of it is here. */
    TB_CLIPBOARD_INCOMING_REFUSED, /* The holder has it in no such form. */
    TB_CLIPBOARD_INCOMING_TOO_LARGE
} tb_clipboard_incoming_state;

typedef struct tb_clipboard_incoming
{
    tb_clipboard_incoming_state state;
    char *bytes; /* The heap's; one byte more than `length` is kept for a NUL. */
    size_t length;
    size_t capacity;
    size_t limit;
} tb_clipboard_incoming;

/* Begin waiting for content of at most `limit` bytes, releasing whatever an
 * earlier transfer left. */
void tb_clipboard_incoming_begin(tb_clipboard_incoming *incoming, size_t limit);

/* The holder answered: it refused; or it will send parts; or these bytes
 * are all of it. */
void tb_clipboard_incoming_answer(tb_clipboard_incoming *incoming, bool refused, bool in_parts,
                                  const void *bytes, size_t length);

/* A part came, while parts are awaited: an empty one is the end. A part at
 * any other time is not this transfer's, and is ignored. */
void tb_clipboard_incoming_part(tb_clipboard_incoming *incoming, const void *bytes, size_t length);

/* Bytes came from a stream with no parts of its own, as a pipe's. */
void tb_clipboard_incoming_append(tb_clipboard_incoming *incoming, const void *bytes,
                                  size_t length);

/* The stream ended: what came is all of it. */
void tb_clipboard_incoming_end(tb_clipboard_incoming *incoming);

/* Whether the transfer is over, one way or another. */
bool tb_clipboard_incoming_finished(const tb_clipboard_incoming *incoming);

/* Take what arrived, with a NUL after it, leaving the transfer empty; the
 * caller frees it. NULL unless the transfer is done. */
void *tb_clipboard_incoming_take(tb_clipboard_incoming *incoming, size_t *length);

/* Release what an unfinished or untaken transfer holds. */
void tb_clipboard_incoming_free(tb_clipboard_incoming *incoming);

#endif
