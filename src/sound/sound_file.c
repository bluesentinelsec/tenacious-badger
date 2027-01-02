/* What files of sound have in common. Their JSON is read strictly: a fault is told with its line,
 * its place in the document and what was expected. */
#include "sound_file.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <stdarg.h>
#include <string.h>

/* How near a value is to where it goes, of its range, when it is taken to be there. */
#define THERE 1e-5f
#define WHERE_SIZE sizeof(((tb_sound_file_error *)0)->where)

typedef struct kept_value
{
    char name[TB_SOUND_NAME_SIZE];
    float value;
    size_t offset; /* In the file, for an error; SIZE_MAX of one a migration made. */
} kept_value;

struct tb_sound_values
{
    kept_value values[TB_SOUND_MOST_VALUES];
    size_t count;
};

/* ---------------------------------------------------------------------------
 * Tables.
 * ------------------------------------------------------------------------- */

size_t tb_sound_table_count(const tb_sound_table *table)
{
    return table->shared_count + table->own_count;
}

const tb_sound_parameter *tb_sound_table_at(const tb_sound_table *table, size_t index)
{
    return index < table->shared_count ? &table->shared[index]
                                       : &table->own[index - table->shared_count];
}

size_t tb_sound_table_find(const tb_sound_table *table, const char *name, size_t length)
{
    const size_t shared = tb_sound_parameter_find(table->shared, table->shared_count, name, length);
    return shared < table->shared_count
               ? shared
               : shared + tb_sound_parameter_find(table->own, table->own_count, name, length);
}

void tb_sound_table_reset(const tb_sound_table *table, float *values)
{
    for (size_t index = 0; index < tb_sound_table_count(table); index++)
    {
        values[index] = tb_sound_table_at(table, index)->normal;
    }
}

bool tb_sound_name_is_right(const char *name, size_t length)
{
    if (length == 0 || length >= TB_SOUND_NAME_SIZE)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char letter = name[index];
        if (!((letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') ||
              letter == '_'))
        {
            return false;
        }
    }
    return true;
}

static bool parameter_is_right(const tb_sound_parameter *parameter)
{
    if (parameter->name == NULL ||
        !tb_sound_name_is_right(parameter->name, tb_str_length(parameter->name)) ||
        !(parameter->minimum <= parameter->normal && parameter->normal <= parameter->maximum))
    {
        return false;
    }
    return parameter->unit != TB_SOUND_UNIT_CHOICE ||
           (parameter->choices != NULL && parameter->minimum == 0.0f);
}

bool tb_sound_table_is_right(const tb_sound_table *table)
{
    if ((table->own == NULL && table->own_count > 0) ||
        table->own_count > TB_SOUND_MOST_VALUES - table->shared_count)
    {
        return false;
    }
    for (size_t index = 0; index < table->own_count; index++)
    {
        const tb_sound_parameter *const parameter = &table->own[index];
        if (!parameter_is_right(parameter))
        {
            return false;
        }
        /* One name is one parameter: the first of it that is found is this one. */
        if (tb_sound_table_find(table, parameter->name, tb_str_length(parameter->name)) !=
            table->shared_count + index)
        {
            return false;
        }
    }
    return true;
}

float tb_sound_parameter_approach(const tb_sound_parameter *parameter, float now, float target,
                                  float share)
{
    const float away = target - now;
    const bool steps = parameter->unit == TB_SOUND_UNIT_CHOICE ||
                       parameter->unit == TB_SOUND_UNIT_COUNT ||
                       parameter->unit == TB_SOUND_UNIT_SWITCH;
    if (steps || fabsf(away) < (parameter->maximum - parameter->minimum) * THERE)
    {
        return target;
    }
    const float moved = now + away * share;
    /* A step too small for the number to hold is as good as there too. */
    return moved == now ? target : moved;
}

/* ---------------------------------------------------------------------------
 * Values of older versions.
 * ------------------------------------------------------------------------- */

static size_t index_of(const tb_sound_values *values, const char *name)
{
    size_t index = 0;
    while (index < values->count && !tb_str_equal(values->values[index].name, name))
    {
        index++;
    }
    return index;
}

bool tb_sound_values_get(const tb_sound_values *values, const char *name, float *value)
{
    TB_ASSERT(values != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(value != NULL);
    const size_t index = index_of(values, name);
    if (index == values->count)
    {
        return false;
    }
    *value = values->values[index].value;
    return true;
}

static bool add_value(tb_sound_values *values, const char *name, size_t length, float value,
                      size_t offset)
{
    if (values->count == TB_SOUND_MOST_VALUES || !tb_sound_name_is_right(name, length))
    {
        return false;
    }
    kept_value *const kept = &values->values[values->count];
    *kept = TB_LITERAL(kept_value){.value = value, .offset = offset};
    memcpy(kept->name, name, length);
    values->count++;
    return true;
}

bool tb_sound_values_set(tb_sound_values *values, const char *name, float value)
{
    TB_ASSERT(values != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = index_of(values, name);
    if (index == values->count)
    {
        return add_value(values, name, tb_str_length(name), value, SIZE_MAX);
    }
    values->values[index].value = value;
    return true;
}

bool tb_sound_values_remove(tb_sound_values *values, const char *name)
{
    TB_ASSERT(values != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = index_of(values, name);
    if (index == values->count)
    {
        return false;
    }
    values->count--;
    values->values[index] = values->values[values->count];
    return true;
}

/* ---------------------------------------------------------------------------
 * JSON.
 * ------------------------------------------------------------------------- */

bool tb_sound_fail(tb_sound_reader *in, tb_sound_file_status status, size_t offset,
                   const char *where, const char *format, ...)
{
    tb_sound_file_error *const error = in->error;
    va_list arguments;
    in->status = status;
    error->line = 1;
    error->column = 1;
    for (size_t at = 0; at < offset && at < in->length; at++)
    {
        error->column++;
        if (in->text[at] == '\n')
        {
            error->line++;
            error->column = 1;
        }
    }
    (void)tb_fmt_buffer(error->where, sizeof(error->where), "%s", where);
    va_start(arguments, format);
    (void)tb_fmt_vbuffer(error->message, sizeof(error->message), format, arguments);
    va_end(arguments);
    return false;
}

const char *tb_sound_string_of(const tb_json_value *value, size_t *length)
{
    return tb_json_type_of(value) == TB_JSON_STRING ? tb_json_as_text(value, length) : NULL;
}

bool tb_sound_key_is(const char *key, size_t length, const char *name)
{
    return tb_str_length(name) == length && memcmp(key, name, length) == 0;
}

bool tb_sound_read_number(tb_sound_reader *in, const tb_json_value *value, const char *where,
                          double least, double most, double *number)
{
    if (!tb_json_as_double(value, number))
    {
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                             "expected a number");
    }
    if (!(*number >= least && *number <= most))
    {
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                             "%g is out of range: expected %g to %g", *number, least, most);
    }
    return true;
}

bool tb_sound_read_pair(tb_sound_reader *in, const tb_json_value *value, const char *where,
                        double most, float *low, float *high)
{
    double numbers[2] = {0};
    if (tb_json_type_of(value) != TB_JSON_ARRAY || tb_json_count(value) != 2)
    {
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                             "expected an array of two numbers, the lowest and the highest");
    }
    for (size_t index = 0; index < 2; index++)
    {
        if (!tb_sound_read_number(in, tb_json_at(value, index), where, 0.0, most, &numbers[index]))
        {
            return false;
        }
    }
    if (numbers[0] > numbers[1])
    {
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                             "the lowest, %g, is above the highest, %g", numbers[0], numbers[1]);
    }
    *low = (float)numbers[0];
    *high = (float)numbers[1];
    return true;
}

static bool read_value(tb_sound_reader *in, const tb_json_value *value,
                       const tb_sound_parameter *parameter, const char *where, float *result)
{
    const size_t offset = tb_json_offset_of(value);
    double number = 0.0;
    size_t length = 0;
    bool on = false;
    if (parameter->unit == TB_SOUND_UNIT_CHOICE)
    {
        const char *const name = tb_sound_string_of(value, &length);
        if (name != NULL && tb_sound_parameter_choice(parameter, name, length, result))
        {
            return true;
        }
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, offset, where,
                             "expected one of %d choices, as \"%s\"", (int)parameter->maximum + 1,
                             parameter->choices[0]);
    }
    if (parameter->unit == TB_SOUND_UNIT_SWITCH)
    {
        if (!tb_json_as_bool(value, &on))
        {
            return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, offset, where,
                                 "expected true or false");
        }
        *result = on ? 1.0f : 0.0f;
        return true;
    }
    if (!tb_sound_read_number(in, value, where, (double)parameter->minimum,
                              (double)parameter->maximum, &number))
    {
        return false;
    }
    *result = (float)number;
    if (parameter->unit == TB_SOUND_UNIT_COUNT && floor(number) != number)
    {
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, offset, where, "expected a whole number");
    }
    return true;
}

static bool read_current(tb_sound_reader *in, const tb_json_value *object, const char *where,
                         const tb_sound_table *table, float *values)
{
    for (size_t index = 0; index < tb_json_count(object); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        char at[WHERE_SIZE] = {0};
        const tb_json_value *const value = tb_json_member_at(object, index, &key, &length);
        const size_t found = tb_sound_table_find(table, key, length);
        (void)tb_fmt_buffer(at, sizeof(at), "%s.%.*s", where, (int)(length < 64 ? length : 64),
                            key);
        if (found == tb_sound_table_count(table))
        {
            return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), at,
                                 "%s has no such parameter", table->owner);
        }
        if (!read_value(in, value, tb_sound_table_at(table, found), at, &values[found]))
        {
            return false;
        }
    }
    return true;
}

/* A value of an older version as a number, whatever it is: a choice by the names it has now. */
static bool read_any(const tb_json_value *value, const tb_sound_table *table, const char *key,
                     size_t key_length, double *number)
{
    size_t length = 0;
    bool on = false;
    float choice = 0.0f;
    const char *const text = tb_sound_string_of(value, &length);
    const size_t found = tb_sound_table_find(table, key, key_length);
    if (tb_json_as_bool(value, &on))
    {
        *number = on ? 1.0 : 0.0;
        return true;
    }
    if (text == NULL)
    {
        return tb_json_as_double(value, number);
    }
    if (found == tb_sound_table_count(table) ||
        !tb_sound_parameter_choice(tb_sound_table_at(table, found), text, length, &choice))
    {
        return false;
    }
    *number = (double)choice;
    return true;
}

static bool read_older(tb_sound_reader *in, const tb_json_value *object, const char *where,
                       const tb_sound_table *table, uint32_t version, tb_sound_values *older,
                       float *values)
{
    for (size_t index = 0; index < tb_json_count(object); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        double number = 0.0;
        const tb_json_value *const value = tb_json_member_at(object, index, &key, &length);
        if (!read_any(value, table, key, length, &number) ||
            !add_value(older, key, length, (float)number, tb_json_offset_of(value)))
        {
            return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value), where,
                                 "no version of %s had such a value", table->owner);
        }
    }
    for (uint32_t from = version; from < table->version; from++)
    {
        if (table->migrate == NULL || !table->migrate(from, older))
        {
            return tb_sound_fail(in, TB_SOUND_FILE_UNSUPPORTED, tb_json_offset_of(object), where,
                                 "%s cannot be brought from version %u to %u", table->owner,
                                 (unsigned)from, (unsigned)from + 1);
        }
    }
    for (size_t index = 0; index < older->count; index++)
    {
        const kept_value *const value = &older->values[index];
        const size_t found = tb_sound_table_find(table, value->name, tb_str_length(value->name));
        if (found == tb_sound_table_count(table))
        {
            return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED,
                                 value->offset == SIZE_MAX ? tb_json_offset_of(object)
                                                           : value->offset,
                                 where, "%s has no parameter %s", table->owner, value->name);
        }
        values[found] = tb_sound_parameter_keep(tb_sound_table_at(table, found), value->value);
    }
    return true;
}

bool tb_sound_read_values(tb_sound_reader *in, const tb_json_value *object, const char *where,
                          const tb_sound_table *table, uint32_t version, float *values)
{
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(object), where,
                             "expected an object");
    }
    if (version > table->version)
    {
        return tb_sound_fail(in, TB_SOUND_FILE_UNSUPPORTED, tb_json_offset_of(object), where,
                             "written for version %u of %s, and this is %u", (unsigned)version,
                             table->owner, (unsigned)table->version);
    }
    if (version == table->version)
    {
        return read_current(in, object, where, table, values);
    }
    tb_sound_values older = TB_ZERO;
    return read_older(in, object, where, table, version, &older, values);
}

const tb_json_value *tb_sound_read_root(tb_sound_reader *in, tb_arena *arena, const char *format,
                                        uint32_t version)
{
    const tb_json_value *root = NULL;
    tb_json_error error = TB_ZERO;
    double number = 0.0;
    size_t length = 0;
    if (tb_json_parse(in->text, in->length, NULL, arena, &root, &error) != TB_JSON_OK)
    {
        (void)tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, error.offset, "", "not JSON: %s",
                            error.reason);
        return NULL;
    }
    if (tb_json_type_of(root) != TB_JSON_OBJECT)
    {
        (void)tb_sound_fail(in, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(root), "",
                            "expected an object");
        return NULL;
    }
    const tb_json_value *const named = tb_json_find(root, "format", 6);
    const char *const text = named == NULL ? NULL : tb_sound_string_of(named, &length);
    if (text == NULL || !tb_sound_key_is(text, length, format))
    {
        (void)tb_sound_fail(in, TB_SOUND_FILE_MALFORMED,
                            tb_json_offset_of(named == NULL ? root : named), "format",
                            "expected \"%s\"", format);
        return NULL;
    }
    const tb_json_value *const versioned = tb_json_find(root, "version", 7);
    if (versioned != NULL &&
        !tb_sound_read_number(in, versioned, "version", 1.0, 1000000.0, &number))
    {
        return NULL;
    }
    if (number > (double)version)
    {
        (void)tb_sound_fail(in, TB_SOUND_FILE_UNSUPPORTED, tb_json_offset_of(versioned), "version",
                            "written by a newer engine: version %g, and this reads %u", number,
                            (unsigned)version);
        return NULL;
    }
    return root;
}

void tb_sound_write_key(tb_json_writer *out, const char *key)
{
    (void)tb_json_write_key(out, key, tb_str_length(key));
}

void tb_sound_write_text(tb_json_writer *out, const char *key, const char *text)
{
    tb_sound_write_key(out, key);
    (void)tb_json_write_string(out, text, tb_str_length(text));
}

void tb_sound_write_number(tb_json_writer *out, float value)
{
    char text[32] = {0};
    for (int digits = 1; digits <= 9; digits++)
    {
        double read = 0.0;
        const size_t length = tb_fmt_buffer(text, sizeof(text), "%.*g", digits, (double)value);
        if (tb_json_number_double(text, length, &read) && (float)read == value)
        {
            (void)tb_json_write_number_text(out, text, length);
            return;
        }
    }
    (void)tb_json_write_double(out, (double)value);
}

static void write_value(tb_json_writer *out, const tb_sound_parameter *parameter, float value)
{
    tb_sound_write_key(out, parameter->name);
    if (parameter->unit == TB_SOUND_UNIT_CHOICE)
    {
        const char *const choice = parameter->choices[(size_t)value];
        (void)tb_json_write_string(out, choice, tb_str_length(choice));
    }
    else if (parameter->unit == TB_SOUND_UNIT_SWITCH)
    {
        (void)tb_json_write_bool(out, value > 0.5f);
    }
    else
    {
        tb_sound_write_number(out, value);
    }
}

void tb_sound_write_values(tb_json_writer *out, const tb_sound_table *table, const float *values)
{
    (void)tb_json_write_begin_object(out);
    for (size_t index = 0; index < tb_sound_table_count(table); index++)
    {
        write_value(out, tb_sound_table_at(table, index), values[index]);
    }
    (void)tb_json_write_end_object(out);
}

/* ---------------------------------------------------------------------------
 * The compact form.
 * ------------------------------------------------------------------------- */

void tb_sound_pack(tb_sound_packer *out, const void *bytes, size_t length)
{
    if (!out->failed && length > 0)
    {
        out->failed = tb_stream_write_all(out->sink, bytes, length) != TB_STREAM_OK;
    }
}

void tb_sound_pack_number(tb_sound_packer *out, uint32_t value, size_t size)
{
    unsigned char bytes[4] = {0};
    for (size_t index = 0; index < size; index++)
    {
        bytes[index] = (unsigned char)((value >> (8 * index)) & 0xFFu);
    }
    tb_sound_pack(out, bytes, size);
}

void tb_sound_pack_float(tb_sound_packer *out, float value)
{
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    tb_sound_pack_number(out, bits, 4);
}

void tb_sound_pack_text(tb_sound_packer *out, const char *text)
{
    const size_t length = tb_str_length(text);
    TB_ASSERT(length < 256);
    tb_sound_pack_number(out, (uint32_t)length, 1);
    tb_sound_pack(out, text, length);
}

void tb_sound_pack_values(tb_sound_packer *out, const tb_sound_table *table, const float *values)
{
    uint32_t count = 0;
    for (size_t index = 0; index < tb_sound_table_count(table); index++)
    {
        count += values[index] != tb_sound_table_at(table, index)->normal ? 1u : 0u;
    }
    tb_sound_pack_number(out, count, 2);
    for (size_t index = 0; index < tb_sound_table_count(table); index++)
    {
        if (values[index] != tb_sound_table_at(table, index)->normal)
        {
            tb_sound_pack_number(out, (uint32_t)index, 2);
            tb_sound_pack_float(out, values[index]);
        }
    }
}

const unsigned char *tb_sound_unpack(tb_sound_unpacker *in, size_t length)
{
    const unsigned char *const bytes = in->bytes + in->at;
    if (in->failed || length > in->length - in->at)
    {
        in->failed = true;
        return NULL;
    }
    in->at += length;
    return bytes;
}

uint32_t tb_sound_unpack_number(tb_sound_unpacker *in, size_t size)
{
    const unsigned char *const bytes = tb_sound_unpack(in, size);
    uint32_t value = 0;
    for (size_t index = 0; bytes != NULL && index < size; index++)
    {
        value |= (uint32_t)bytes[index] << (8 * index);
    }
    return value;
}

float tb_sound_unpack_float(tb_sound_unpacker *in)
{
    const uint32_t bits = tb_sound_unpack_number(in, 4);
    float value = 0.0f;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

bool tb_sound_unpack_text(tb_sound_unpacker *in, char *text, size_t size)
{
    const size_t length = tb_sound_unpack_number(in, 1);
    const unsigned char *const bytes = length < size ? tb_sound_unpack(in, length) : NULL;
    memset(text, 0, size);
    if (bytes != NULL)
    {
        memcpy(text, bytes, length);
    }
    return bytes != NULL;
}

bool tb_sound_unpack_values(tb_sound_unpacker *in, const tb_sound_table *table, float *values)
{
    const size_t count = tb_sound_unpack_number(in, 2);
    for (size_t index = 0; index < count; index++)
    {
        const size_t number = tb_sound_unpack_number(in, 2);
        const float value = tb_sound_unpack_float(in);
        if (in->failed || number >= tb_sound_table_count(table) ||
            tb_sound_parameter_keep(tb_sound_table_at(table, number), value) != value)
        {
            return false;
        }
        values[number] = value;
    }
    return !in->failed;
}
