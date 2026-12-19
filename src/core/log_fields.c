/* A record's fields: making them, checking them, and the formatters that
 * write them, as JSON and as key=value pairs. */
#include "badger/assert.h"
#include "badger/decimal.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/str.h"
#include "badger/utf8.h"
#include "log_internal.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Making fields.
 * ------------------------------------------------------------------------- */

tb_log_field tb_log_field_text(const char *key, const char *text)
{
    tb_log_field field = {0};
    TB_ASSERT(text != NULL);
    field.key = key;
    field.type = TB_LOG_FIELD_TEXT;
    field.text = text;
    field.length = tb_str_length(text);
    return field;
}

tb_log_field tb_log_field_integer(const char *key, int64_t value)
{
    tb_log_field field = {0};
    field.key = key;
    field.type = TB_LOG_FIELD_INTEGER;
    field.integer = value;
    return field;
}

tb_log_field tb_log_field_unsigned(const char *key, uint64_t value)
{
    tb_log_field field = {0};
    field.key = key;
    field.type = TB_LOG_FIELD_UNSIGNED;
    field.unsigned_integer = value;
    return field;
}

tb_log_field tb_log_field_number(const char *key, double value)
{
    tb_log_field field = {0};
    field.key = key;
    field.type = TB_LOG_FIELD_NUMBER;
    field.number = value;
    return field;
}

tb_log_field tb_log_field_boolean(const char *key, bool value)
{
    tb_log_field field = {0};
    field.key = key;
    field.type = TB_LOG_FIELD_BOOLEAN;
    field.boolean = value;
    return field;
}

/* ---------------------------------------------------------------------------
 * Checking fields.
 * ------------------------------------------------------------------------- */

static bool tb_log_is_letter(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
}

/* The names of a record's own parts, which the formatters write as keys. */
static bool tb_log_key_is_reserved(const char *key)
{
    static const char *const reserved[] = {"time", "level", "name",  "message",
                                           "file", "line",  "thread"};
    for (size_t index = 0; index < sizeof(reserved) / sizeof(reserved[0]); index++)
    {
        if (tb_str_equal(key, reserved[index]))
        {
            return true;
        }
    }
    return false;
}

static bool tb_log_key_is_valid(const char *key)
{
    size_t length = {0};
    if (key == NULL || (!tb_log_is_letter(key[0]) && key[0] != '_'))
    {
        return false;
    }
    for (length = 1; key[length] != '\0'; length++)
    {
        const char byte = key[length];
        const bool is_digit = byte >= '0' && byte <= '9';
        const bool is_mark = byte == '_' || byte == '.' || byte == '-';
        if (length == TB_LOG_FIELD_KEY_MOST || (!tb_log_is_letter(byte) && !is_digit && !is_mark))
        {
            return false;
        }
    }
    return !tb_log_key_is_reserved(key);
}

static bool tb_log_field_is_valid(const tb_log_field *field)
{
    if (!tb_log_key_is_valid(field->key))
    {
        return false;
    }
    switch (field->type)
    {
    case TB_LOG_FIELD_TEXT:
        return field->text != NULL || field->length == 0;
    case TB_LOG_FIELD_INTEGER:
    case TB_LOG_FIELD_UNSIGNED:
    case TB_LOG_FIELD_NUMBER:
    case TB_LOG_FIELD_BOOLEAN:
        return true;
    }
    return false;
}

tb_log_result tb_log_fields_check(const tb_log_field *fields, size_t count)
{
    TB_ASSERT(fields != NULL || count == 0);
    if (count > TB_LOG_FIELD_MOST)
    {
        return TB_LOG_TOO_LARGE;
    }
    for (size_t index = 0; index < count; index++)
    {
        if (!tb_log_field_is_valid(&fields[index]))
        {
            return TB_LOG_INVALID;
        }
    }
    return TB_LOG_OK;
}

bool tb_log_keys_equal(const char *left, const char *right)
{
    return left == right || tb_str_equal(left, right);
}

/* ---------------------------------------------------------------------------
 * Writing values.
 * ------------------------------------------------------------------------- */

/* U+FFFD, written in place of a byte that is not part of well-formed UTF-8. */
static const char tb_log_replacement[] = "\xef\xbf\xbd";

static void tb_log_put_literal(tb_log_text *text, const char *literal, size_t length)
{
    tb_log_text_put(text, literal, length);
}

#define TB_LOG_PUT(text, literal) tb_log_put_literal((text), (literal), sizeof(literal) - 1)

/* The escape of a byte inside a JSON string, or NULL for a byte that is
 * written as it is. `spare` is room for the escapes that have no short form. */
static const char *tb_log_escape_of(unsigned char byte, char spare[8])
{
    static const char digits[] = "0123456789abcdef";
    switch (byte)
    {
    case '"':
        return "\\\"";
    case '\\':
        return "\\\\";
    case '\n':
        return "\\n";
    case '\r':
        return "\\r";
    case '\t':
        return "\\t";
    case '\b':
        return "\\b";
    case '\f':
        return "\\f";
    default:
        break;
    }
    if (byte >= 0x20 && byte != 0x7f)
    {
        return NULL;
    }
    spare[0] = '\\';
    spare[1] = 'u';
    spare[2] = '0';
    spare[3] = '0';
    spare[4] = digits[byte >> 4];
    spare[5] = digits[byte & 0x0f];
    spare[6] = '\0';
    return spare;
}

/* Bytes as the inside of a JSON string: quotes, backslashes and control
 * characters escaped, well-formed UTF-8 as it is, and U+FFFD for each byte
 * of anything else. */
static void tb_log_put_escaped(tb_log_text *text, const char *bytes, size_t length)
{
    size_t run = {0}; /* where the bytes not yet written begin */
    size_t at = {0};
    if (length == 0)
    {
        return;
    }
    while (at < length)
    {
        const unsigned char byte = (unsigned char)bytes[at];
        char spare[8] = {0};
        const char *escape = NULL;
        uint32_t scalar = {0};
        size_t next = {0};
        if (byte >= 0x80)
        {
            if (tb_utf8_decode(bytes, length, at, &scalar, &next))
            {
                at = next;
                continue;
            }
            escape = tb_log_replacement;
        }
        else
        {
            escape = tb_log_escape_of(byte, spare);
        }
        if (escape == NULL)
        {
            at++;
            continue;
        }
        tb_log_text_put(text, bytes + run, at - run);
        tb_log_text_put_string(text, escape);
        at++;
        run = at;
    }
    tb_log_text_put(text, bytes + run, length - run);
}

static void tb_log_put_quoted(tb_log_text *text, const char *bytes, size_t length)
{
    TB_LOG_PUT(text, "\"");
    tb_log_put_escaped(text, bytes, length);
    TB_LOG_PUT(text, "\"");
}

/* Whether logfmt writes text without quotes: something, with no space, no
 * control character, no quote, no equals sign and no backslash, all of it
 * well-formed UTF-8. */
static bool tb_log_text_is_bare(const char *bytes, size_t length)
{
    size_t error = {0};
    if (length == 0)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const unsigned char byte = (unsigned char)bytes[index];
        if (byte <= 0x20 || byte == 0x7f || byte == '"' || byte == '=' || byte == '\\')
        {
            return false;
        }
    }
    return tb_utf8_validate(bytes, length, &error);
}

static void tb_log_put_logfmt_text(tb_log_text *text, const char *bytes, size_t length)
{
    if (tb_log_text_is_bare(bytes, length))
    {
        tb_log_text_put(text, bytes, length);
        return;
    }
    tb_log_put_quoted(text, bytes, length);
}

/* A number as the shortest decimal that reads back as the same value. JSON
 * has no spelling for an infinity or NaN: there, they are null. */
static void tb_log_put_number(tb_log_text *text, double value, bool json)
{
    char digits[TB_DECIMAL_SHORTEST_SIZE] = {0};
    size_t required = {0};
    if (json && value - value != 0.0)
    {
        TB_LOG_PUT(text, "null");
        return;
    }
    if (tb_decimal_shortest(value, digits, sizeof(digits), &required) == TB_DECIMAL_OK)
    {
        tb_log_text_put(text, digits, required - 1);
    }
}

/* A field's value, as JSON writes it or as logfmt does. They differ in text,
 * and in a number that is not finite. */
static void tb_log_put_value(tb_log_text *text, const tb_log_field *field, bool json)
{
    switch (field->type)
    {
    case TB_LOG_FIELD_TEXT:
        if (json)
        {
            tb_log_put_quoted(text, field->text, field->length);
        }
        else
        {
            tb_log_put_logfmt_text(text, field->text, field->length);
        }
        return;
    case TB_LOG_FIELD_INTEGER:
        (void)tb_fmt_write(tb_log_text_put, text, "%lld", (long long)field->integer);
        return;
    case TB_LOG_FIELD_UNSIGNED:
        (void)tb_fmt_write(tb_log_text_put, text, "%llu",
                           (unsigned long long)field->unsigned_integer);
        return;
    case TB_LOG_FIELD_NUMBER:
        tb_log_put_number(text, field->number, json);
        return;
    case TB_LOG_FIELD_BOOLEAN:
        if (field->boolean)
        {
            TB_LOG_PUT(text, "true");
        }
        else
        {
            TB_LOG_PUT(text, "false");
        }
        return;
    }
    /* A type that is none, in a record made by hand: no value. */
    if (json)
    {
        TB_LOG_PUT(text, "null");
    }
    else
    {
        TB_LOG_PUT(text, "\"\"");
    }
}

/* ---------------------------------------------------------------------------
 * Writing records.
 * ------------------------------------------------------------------------- */

static const char *tb_log_string_or_empty(const char *string)
{
    return string != NULL ? string : "";
}

void tb_log_put_fields(tb_log_text *text, const tb_log_record *record)
{
    for (size_t index = 0; index < record->field_count; index++)
    {
        const tb_log_field *const field = &record->fields[index];
        TB_LOG_PUT(text, " ");
        tb_log_text_put_string(text, field->key);
        TB_LOG_PUT(text, "=");
        tb_log_put_value(text, field, false);
    }
}

void tb_log_put_json(tb_log_text *text, const tb_log_record *record)
{
    const char *const level = tb_log_string_or_empty(record->level_name);
    const char *const name = tb_log_string_or_empty(record->name);
    const char *const file = tb_log_base_name(tb_log_string_or_empty(record->file));
    TB_LOG_PUT(text, "{\"time\":\"");
    tb_log_put_time(text, record);
    TB_LOG_PUT(text, "\",\"level\":");
    tb_log_put_quoted(text, level, tb_str_length(level));
    TB_LOG_PUT(text, ",\"name\":");
    tb_log_put_quoted(text, name, tb_str_length(name));
    if (file[0] != '\0')
    {
        TB_LOG_PUT(text, ",\"file\":");
        tb_log_put_quoted(text, file, tb_str_length(file));
    }
    if (record->line != 0)
    {
        (void)tb_fmt_write(tb_log_text_put, text, ",\"line\":%d", record->line);
    }
    (void)tb_fmt_write(tb_log_text_put, text, ",\"thread\":%llu",
                       (unsigned long long)record->thread);
    TB_LOG_PUT(text, ",\"message\":");
    tb_log_put_quoted(text, record->message, record->message != NULL ? record->length : 0);
    for (size_t index = 0; index < record->field_count; index++)
    {
        const tb_log_field *const field = &record->fields[index];
        TB_LOG_PUT(text, ",\"");
        tb_log_text_put_string(text, field->key);
        TB_LOG_PUT(text, "\":");
        tb_log_put_value(text, field, true);
    }
    TB_LOG_PUT(text, "}");
}

void tb_log_put_logfmt(tb_log_text *text, const tb_log_record *record)
{
    const char *const level = tb_log_string_or_empty(record->level_name);
    const char *const name = tb_log_string_or_empty(record->name);
    const char *const file = tb_log_base_name(tb_log_string_or_empty(record->file));
    TB_LOG_PUT(text, "time=");
    tb_log_put_time(text, record);
    TB_LOG_PUT(text, " level=");
    tb_log_put_logfmt_text(text, level, tb_str_length(level));
    TB_LOG_PUT(text, " name=");
    tb_log_put_logfmt_text(text, name, tb_str_length(name));
    if (file[0] != '\0')
    {
        TB_LOG_PUT(text, " file=");
        tb_log_put_logfmt_text(text, file, tb_str_length(file));
    }
    if (record->line != 0)
    {
        (void)tb_fmt_write(tb_log_text_put, text, " line=%d", record->line);
    }
    (void)tb_fmt_write(tb_log_text_put, text, " thread=%llu", (unsigned long long)record->thread);
    TB_LOG_PUT(text, " message=");
    tb_log_put_logfmt_text(text, record->message, record->message != NULL ? record->length : 0);
    tb_log_put_fields(text, record);
}

size_t tb_log_format_record_json(const tb_log_record *record, char *buffer, size_t capacity)
{
    tb_log_text text = {0};
    size_t length = {0};
    TB_ASSERT(record != NULL && (buffer != NULL || capacity == 0));
    TB_ASSERT(record->fields != NULL || record->field_count == 0);
    tb_log_text_start(&text);
    tb_log_put_json(&text, record);
    length = tb_log_text_copy(&text, buffer, capacity);
    tb_log_text_end(&text);
    return length;
}

size_t tb_log_format_record_logfmt(const tb_log_record *record, char *buffer, size_t capacity)
{
    tb_log_text text = {0};
    size_t length = {0};
    TB_ASSERT(record != NULL && (buffer != NULL || capacity == 0));
    TB_ASSERT(record->fields != NULL || record->field_count == 0);
    tb_log_text_start(&text);
    tb_log_put_logfmt(&text, record);
    length = tb_log_text_copy(&text, buffer, capacity);
    tb_log_text_end(&text);
    return length;
}
