/* C structures as JSON: the JSON reader's values and the JSON writer as the
 * two sides of the walk of data_struct.c, a structure's defaults from their
 * JSON text, and a structure saved to a file and loaded from one. */
#include "data_struct.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/str.h"

#include <string.h>

/* The most bytes of a structure's file. */
#define TB_DATA_STRUCT_MOST_BYTES ((size_t)64 * 1024 * 1024)

/* ---------------------------------------------------------------------------
 * JSON as a source.
 * ------------------------------------------------------------------------- */

static tb_data_shape tb_data_json_shape(const void *value)
{
    switch (tb_json_type_of((const tb_json_value *)value))
    {
    case TB_JSON_NULL:
        return TB_DATA_NULL;
    case TB_JSON_BOOL:
        return TB_DATA_BOOL;
    case TB_JSON_NUMBER:
        return TB_DATA_NUMBER;
    case TB_JSON_STRING:
        return TB_DATA_STRING;
    case TB_JSON_ARRAY:
        return TB_DATA_ARRAY;
    case TB_JSON_OBJECT:
        break;
    }
    return TB_DATA_OBJECT;
}

static bool tb_data_json_bool(const void *value)
{
    bool held = false;
    (void)tb_json_as_bool((const tb_json_value *)value, &held);
    return held;
}

static bool tb_data_json_int(const void *value, int64_t *out)
{
    return tb_json_as_int64((const tb_json_value *)value, out);
}

static bool tb_data_json_number(const void *value, double *out)
{
    return tb_json_as_double((const tb_json_value *)value, out);
}

static const char *tb_data_json_text(const void *value, size_t *length)
{
    return tb_json_as_text((const tb_json_value *)value, length);
}

static size_t tb_data_json_count(const void *value)
{
    return tb_json_count((const tb_json_value *)value);
}

static const void *tb_data_json_element(const void *array, size_t index)
{
    return tb_json_at((const tb_json_value *)array, index);
}

static const void *tb_data_json_member(const void *object, size_t index, const char **key)
{
    size_t length = 0;
    return tb_json_member_at((const tb_json_value *)object, index, key, &length);
}

static size_t tb_data_json_offset(const void *value)
{
    return tb_json_offset_of((const tb_json_value *)value);
}

static const tb_data_struct_source tb_data_json_source = {.shape = tb_data_json_shape,
                                                          .as_bool = tb_data_json_bool,
                                                          .as_int = tb_data_json_int,
                                                          .as_number = tb_data_json_number,
                                                          .as_text = tb_data_json_text,
                                                          .count = tb_data_json_count,
                                                          .element = tb_data_json_element,
                                                          .member = tb_data_json_member,
                                                          .offset = tb_data_json_offset};

/* ---------------------------------------------------------------------------
 * The JSON writer as a sink. A place is the writer: it writes in order.
 * What the walk gives it was checked, so only the stream can refuse, which
 * the writer reports when it is finished.
 * ------------------------------------------------------------------------- */

static void *tb_data_json_put_key(void *object, const char *key)
{
    (void)tb_json_write_key((tb_json_writer *)object, key, tb_str_length(key));
    return object;
}

static void *tb_data_json_next(void *array)
{
    return array;
}

static void tb_data_json_begin_object(void *place)
{
    (void)tb_json_write_begin_object((tb_json_writer *)place);
}

static void tb_data_json_end_object(void *place)
{
    (void)tb_json_write_end_object((tb_json_writer *)place);
}

static void tb_data_json_begin_array(void *place)
{
    (void)tb_json_write_begin_array((tb_json_writer *)place);
}

static void tb_data_json_end_array(void *place)
{
    (void)tb_json_write_end_array((tb_json_writer *)place);
}

static void tb_data_json_put_bool(void *place, bool value)
{
    (void)tb_json_write_bool((tb_json_writer *)place, value);
}

static void tb_data_json_put_int(void *place, int64_t value)
{
    (void)tb_json_write_int64((tb_json_writer *)place, value);
}

static void tb_data_json_put_number(void *place, double value)
{
    (void)tb_json_write_double((tb_json_writer *)place, value);
}

static void tb_data_json_put_text(void *place, const char *text, size_t length)
{
    (void)tb_json_write_string((tb_json_writer *)place, text, length);
}

static const tb_data_struct_sink tb_data_json_sink = {.member = tb_data_json_put_key,
                                                      .element = tb_data_json_next,
                                                      .begin_object = tb_data_json_begin_object,
                                                      .end_object = tb_data_json_end_object,
                                                      .begin_array = tb_data_json_begin_array,
                                                      .end_array = tb_data_json_end_array,
                                                      .put_bool = tb_data_json_put_bool,
                                                      .put_int = tb_data_json_put_int,
                                                      .put_number = tb_data_json_put_number,
                                                      .put_text = tb_data_json_put_text};

static void tb_data_struct_error_clear(tb_data_struct_error *error)
{
    if (error != NULL)
    {
        *error = TB_LITERAL(tb_data_struct_error){.reason = ""};
    }
}

/* A failure that is of no member: of the text or the file as a whole. */
static tb_data_result tb_data_struct_fail(tb_data_struct_error *error, tb_data_result result,
                                          const char *name, const char *reason, size_t line,
                                          size_t column)
{
    if (error == NULL)
    {
        return result;
    }
    *error = TB_LITERAL(tb_data_struct_error){
        .result = result, .reason = reason, .line = line, .column = column};
    if (line != 0)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s%s%zu:%zu: %s",
                            name != NULL ? name : "", name != NULL ? ":" : "", line, column,
                            reason);
    }
    else
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s%s%s",
                            name != NULL ? name : "", name != NULL ? ": " : "", reason);
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * To and from JSON.
 * ------------------------------------------------------------------------- */

tb_data_result tb_data_struct_write_json(const tb_data_member *members, size_t count,
                                         const void *object, tb_json_writer *writer,
                                         tb_data_struct_error *error)
{
    tb_data_struct_walk walk = {.error = error};

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    TB_ASSERT(writer != NULL);
    tb_data_struct_error_clear(error);
    return tb_data_struct_write(&walk, &tb_data_json_sink, members, count, object, writer);
}

tb_data_result tb_data_struct_read_json(const tb_data_member *members, size_t count, void *object,
                                        const tb_json_value *value, tb_data_struct_error *error)
{
    tb_data_struct_walk walk = {.error = error, .source = &tb_data_json_source};

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    TB_ASSERT(value != NULL);
    tb_data_struct_error_clear(error);
    return tb_data_struct_read(&walk, members, count, object, value);
}

tb_data_result tb_data_struct_save(const tb_data_member *members, size_t count, const void *object,
                                   tb_stream *sink, tb_data_struct_error *error)
{
    TB_ASSERT(sink != NULL);
    tb_json_writer *const writer = tb_json_writer_create(sink, TB_JSON_INDENTED, NULL);
    tb_data_result result = tb_data_struct_write_json(members, count, object, writer, error);

    if (result == TB_DATA_OK && tb_json_writer_finish(writer) != TB_JSON_OK)
    {
        result = tb_data_struct_fail(error, TB_DATA_OUTPUT_FAILED, NULL,
                                     "the stream refused what was written", 0, 0);
    }
    tb_json_writer_destroy(writer);
    return result;
}

tb_data_result tb_data_struct_load(const tb_data_member *members, size_t count, void *object,
                                   const char *text, size_t length, const char *name,
                                   tb_data_struct_error *error)
{
    const tb_json_options options = {.flags =
                                         TB_JSON_ALLOW_COMMENTS | TB_JSON_ALLOW_TRAILING_COMMAS};
    tb_data_struct_walk walk = {.error = error,
                                .source = &tb_data_json_source,
                                .name = name,
                                .text = text,
                                .text_length = length};
    const tb_json_value *root = NULL;
    tb_json_error wrong = TB_ZERO;
    tb_data_result result = TB_DATA_OK;

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    TB_ASSERT(text != NULL || length == 0);
    tb_data_struct_error_clear(error);
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    const tb_json_result parsed = tb_json_parse(text, length, &options, arena, &root, &wrong);
    if (parsed == TB_JSON_TOO_LARGE || parsed == TB_JSON_TOO_DEEP || parsed == TB_JSON_NO_MEMORY)
    {
        result = tb_data_struct_fail(error, TB_DATA_TOO_LARGE, name, "too large", 0, 0);
    }
    else if (parsed != TB_JSON_OK)
    {
        result = tb_data_struct_fail(error, TB_DATA_MALFORMED, name,
                                     wrong.reason != NULL && wrong.reason[0] != '\0' ? wrong.reason
                                                                                     : "not JSON",
                                     wrong.line, wrong.column);
    }
    else
    {
        result = tb_data_struct_read(&walk, members, count, object, root);
    }
    tb_arena_destroy(arena);
    return result;
}

/* ---------------------------------------------------------------------------
 * Defaults.
 * ------------------------------------------------------------------------- */

static tb_data_result tb_data_default_members(tb_data_struct_walk *walk,
                                              const tb_data_member *members, size_t count,
                                              void *object, tb_arena *arena);

/* A member with no default of its own: its kind's. */
static tb_data_result tb_data_default_kind(tb_data_struct_walk *walk, const tb_data_member *member,
                                           void *object, tb_arena *arena)
{
    static const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const size_t elements = member->count > 1 ? member->count : 1;

    for (size_t index = 0; index < elements; index++)
    {
        tb_data_value held = {.kind = member->kind};
        if (member->kind == TB_DATA_KIND_STRUCT && member->members != NULL && member->size != 0)
        {
            unsigned char *const at =
                (unsigned char *)object + member->offset + index * member->size;
            const tb_data_result result =
                tb_data_default_members(walk, member->members, member->member_count, at, arena);
            if (result != TB_DATA_OK)
            {
                return result;
            }
            continue;
        }
        if (member->kind == TB_DATA_KIND_COLOR)
        {
            memcpy(held.vector, white, sizeof(white));
        }
        if (!tb_data_member_set(member, object, index, &held))
        {
            return tb_data_struct_fail(walk->error, TB_DATA_INVALID, member->name,
                                       "a row that describes no member", 0, 0);
        }
    }
    return TB_DATA_OK;
}

static tb_data_result tb_data_default_members(tb_data_struct_walk *walk,
                                              const tb_data_member *members, size_t count,
                                              void *object, tb_arena *arena)
{
    for (size_t row = 0; row < count; row++)
    {
        const tb_data_member *const member = &members[row];
        tb_data_result result = TB_DATA_OK;

        if (member->default_json == NULL)
        {
            result = tb_data_default_kind(walk, member, object, arena);
        }
        else
        {
            const tb_arena_mark mark = tb_arena_get_mark(arena);
            const tb_json_value *root = NULL;
            /* The member's own name is the error's: the default is no file's. */
            const tb_data_member one = *member;
            /* Wrapped in an object of its name, so that it is read as a
             * file's value of the member is. */
            char *const text =
                tb_fmt_string(NULL, "{\"%s\": %s}", member->name != NULL ? member->name : "",
                              member->default_json);
            if (tb_json_parse(text, tb_str_length(text), NULL, arena, &root, NULL) != TB_JSON_OK)
            {
                result = tb_data_struct_fail(walk->error, TB_DATA_INVALID, member->name,
                                             "a default that is not JSON", 0, 0);
            }
            else
            {
                result = tb_data_struct_read(walk, &one, 1, object, root);
            }
            tb_str_free(NULL, text);
            tb_arena_rewind(arena, mark);
        }
        if (result != TB_DATA_OK)
        {
            return result;
        }
    }
    return TB_DATA_OK;
}

tb_data_result tb_data_struct_defaults(const tb_data_member *members, size_t count, void *object,
                                       tb_data_struct_error *error)
{
    tb_data_struct_walk walk = {.error = error, .source = &tb_data_json_source};

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    tb_data_struct_error_clear(error);
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    const tb_data_result result = tb_data_default_members(&walk, members, count, object, arena);
    tb_arena_destroy(arena);
    return result;
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

tb_data_result tb_data_struct_save_file(const char *path, const tb_data_member *members,
                                        size_t count, const void *object,
                                        tb_data_struct_error *error)
{
    tb_stream text = {0};
    size_t length = 0;

    TB_ASSERT(path != NULL);
    /* Written whole in memory first: a structure that cannot be written
     * leaves the file as it was. */
    tb_stream_open_buffer(NULL, &text);
    tb_data_result result = tb_data_struct_save(members, count, object, &text, error);
    if (result == TB_DATA_OK)
    {
        const unsigned char *const bytes = tb_stream_buffer_bytes(&text, &length);
        const tb_fs_result replaced =
            tb_fs_replace_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, bytes, length);
        if (replaced != TB_FS_OK)
        {
            result = tb_data_struct_fail(error, TB_DATA_OUTPUT_FAILED, path,
                                         tb_fs_result_name(replaced), 0, 0);
        }
    }
    (void)tb_stream_close(&text);
    return result;
}

tb_data_result tb_data_struct_load_file(const char *path, const tb_data_member *members,
                                        size_t count, void *object, tb_data_struct_error *error)
{
    tb_fs_buffer buffer = {0};

    TB_ASSERT(path != NULL);
    const tb_fs_result read = tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                              NULL, TB_DATA_STRUCT_MOST_BYTES, &buffer);
    if (read != TB_FS_OK)
    {
        tb_data_result result = TB_DATA_INPUT_FAILED;
        if (read == TB_FS_NOT_FOUND)
        {
            result = TB_DATA_NOT_FOUND;
        }
        else if (read == TB_FS_TOO_LARGE)
        {
            result = TB_DATA_TOO_LARGE;
        }
        return tb_data_struct_fail(error, result, path, tb_fs_result_name(read), 0, 0);
    }
    const tb_data_result result = tb_data_struct_load(
        members, count, object, (const char *)buffer.data, buffer.length, path, error);
    tb_fs_buffer_free(&buffer);
    return result;
}
