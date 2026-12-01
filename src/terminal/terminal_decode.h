/* The decoder of what terminals send: bytes in, events out. It is standard
 * C, the same on every platform, and keeps no state but what it is given,
 * so it is fed and checked a byte at a time. */
#ifndef TB_TERMINAL_DECODE_H
#define TB_TERMINAL_DECODE_H

#include "badger/array.h"
#include "badger/terminal.h"

#include <stdbool.h>
#include <stddef.h>

/* The longest sequence held while its end is awaited. A longer one is not
 * a sequence any terminal sends, and is dropped. */
#define TB_TERMINAL_DECODE_PENDING 64

/* Receives each event decoded. A paste's text is valid for the call. */
typedef void tb_terminal_decode_sink(void *context, const tb_terminal_event *event);

typedef struct tb_terminal_decoder
{
    /* Bytes of a sequence or a character whose end has not come. */
    unsigned char pending[TB_TERMINAL_DECODE_PENDING];
    size_t pending_length;
    /* Between the start and the end of a bracketed paste: its bytes. */
    bool in_paste;
    tb_array *paste; /* char */
} tb_terminal_decoder;

/* Ready a decoder, its memory from `allocator`; NULL for the heap. */
void tb_terminal_decoder_init(tb_terminal_decoder *decoder, const tb_allocator *allocator);

/* Release a decoder's memory. */
void tb_terminal_decoder_release(tb_terminal_decoder *decoder);

/* Decode bytes, giving `sink` each event they complete, in order. */
void tb_terminal_decoder_feed(tb_terminal_decoder *decoder, const char *bytes, size_t length,
                              tb_terminal_decode_sink *sink, void *context);

/* Whether bytes wait for the rest of a sequence: the caller waits a little
 * for more, then flushes. A paste is not waiting; it ends when it ends. */
bool tb_terminal_decoder_waiting(const tb_terminal_decoder *decoder);

/* Give what waits as keys: a lone Escape is the Escape key, Escape and one
 * byte is Alt with that key, and the bytes of a sequence cut short are the
 * Escape key and characters. */
void tb_terminal_decoder_flush(tb_terminal_decoder *decoder, tb_terminal_decode_sink *sink,
                               void *context);

/* At the end of the input: flush, and give a paste that never ended as a
 * paste. */
void tb_terminal_decoder_finish(tb_terminal_decoder *decoder, tb_terminal_decode_sink *sink,
                                void *context);

#endif
