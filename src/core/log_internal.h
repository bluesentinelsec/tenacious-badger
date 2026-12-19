/* What log.c shares with the other sources of the logger. Private to the
 * engine. */
#ifndef TB_LOG_INTERNAL_H
#define TB_LOG_INTERNAL_H

#include "badger/file.h"
#include "badger/log.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Text built for a record: on the stack while it is short. (log.c)
 * ------------------------------------------------------------------------- */

/* Bytes a record's text is built in before it needs the heap. */
#define TB_LOG_TEXT_LOCAL 512

typedef struct tb_log_text
{
    char *bytes;
    size_t length;
    size_t capacity;
    char local[TB_LOG_TEXT_LOCAL];
} tb_log_text;

void tb_log_text_start(tb_log_text *text);
void tb_log_text_end(tb_log_text *text);
/* Appends bytes and keeps the text terminated; running out of memory is
 * fatal. `context` is a tb_log_text: it is a tb_log_sink and a tb_fmt_sink. */
void tb_log_text_put(void *context, const char *bytes, size_t length);
void tb_log_text_put_string(tb_log_text *text, const char *string);
/* Copies as much of the text as fits into a caller's buffer, terminated, and
 * returns the text's whole length. */
size_t tb_log_text_copy(const tb_log_text *text, char *buffer, size_t capacity);

/* A whole number in decimal digits. A record has several, and none needs a
 * format to be read for it. */
void tb_log_put_unsigned(tb_log_text *text, uint64_t value);
void tb_log_put_integer(tb_log_text *text, int64_t value);
/* A record's `{time}`: UTC, with milliseconds. */
void tb_log_put_time(tb_log_text *text, const tb_log_record *record);
/* A path's last part. */
const char *tb_log_base_name(const char *path);

/* ---------------------------------------------------------------------------
 * Fields and the formatters that write them. (log_fields.c)
 * ------------------------------------------------------------------------- */

/* Whether two valid keys are the same key. */
bool tb_log_keys_equal(const char *left, const char *right);
/* A record's fields as ` key=value`, a space before each. */
void tb_log_put_fields(tb_log_text *text, const tb_log_record *record);
/* A record as one JSON object, and as key=value pairs: no final newline. */
void tb_log_put_json(tb_log_text *text, const tb_log_record *record);
void tb_log_put_logfmt(tb_log_text *text, const tb_log_record *record);

/* ---------------------------------------------------------------------------
 * The file of a file handler, and its rotation. (log_file.c)
 *
 * None of it is synchronized: the logger calls it under its lock.
 * ------------------------------------------------------------------------- */

typedef struct tb_log_file
{
    tb_file file;
    bool is_open;
    char *path;            /* owned */
    uint64_t size;         /* bytes the file holds */
    uint64_t maximum_size; /* 0 never rotates */
    size_t kept_files;
    bool rotation_failed;        /* whether the last rotation by size failed */
    uint64_t rotation_failed_at; /* when, by tb_platform_clock_nanoseconds() */
} tb_log_file;

/* Opens the file as the options say. On failure the state holds nothing. */
tb_log_result tb_log_file_open(tb_log_file *state, const char *path,
                               const tb_log_file_options *options);
/* Writes a record whole and flushes it, rotating first when it would take the
 * file past its size. Returns whether the record was written; `rotation_failed` says
 * whether a rotation it needed failed, after which it wrote to the same file. */
bool tb_log_file_write(tb_log_file *state, const char *bytes, size_t length, bool *rotation_failed);
/* Rotates now. On failure the same file is open again, where it can be. */
bool tb_log_file_rotate(tb_log_file *state);
bool tb_log_file_flush(tb_log_file *state);
/* Closes the file and frees the path; false when closing failed. */
bool tb_log_file_close(tb_log_file *state);

#endif
