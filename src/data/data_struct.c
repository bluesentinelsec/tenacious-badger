/* C structures by a table of their members: an element read and written by
 * its offset, and a whole structure set to its defaults, compared, checked,
 * and walked to and from a tree of values. JSON's side of the walk and the
 * files are in data_struct_json.c, a document's nodes in data_struct_node.c. */
#include "data_struct.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <float.h>
#include <math.h>
#include <string.h>

#define TB_DATA_COLOR_COUNT ((size_t)4)

/* ---------------------------------------------------------------------------
 * What a member is in memory.
 * ------------------------------------------------------------------------- */

static bool tb_data_kind_is_text(tb_data_kind kind)
{
    return kind == TB_DATA_KIND_STRING || kind == TB_DATA_KIND_RESOURCE ||
           kind == TB_DATA_KIND_SCENE || kind == TB_DATA_KIND_ACTOR;
}

/* The floats of a vector or a color; 0 for another kind. */
static size_t tb_data_kind_floats(tb_data_kind kind)
{
    switch (kind)
    {
    case TB_DATA_KIND_VEC2:
        return 2;
    case TB_DATA_KIND_VEC3:
        return 3;
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
        return 4;
    case TB_DATA_KIND_BOOL:
    case TB_DATA_KIND_INT:
    case TB_DATA_KIND_FLOAT:
    case TB_DATA_KIND_STRING:
    case TB_DATA_KIND_ENUM:
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
    case TB_DATA_KIND_ACTOR:
    case TB_DATA_KIND_LIST:
    case TB_DATA_KIND_MAP:
    case TB_DATA_KIND_STRUCT:
    case TB_DATA_KIND_COMPONENTS:
    case TB_DATA_KIND_ANY:
        break;
    }
    return 0;
}

/* The bytes of one element of a member; 0 for a row that describes no
 * member: a kind a structure cannot hold, or a size its kind has not. */
static size_t tb_data_member_bytes(const tb_data_member *member)
{
    const size_t floats = tb_data_kind_floats(member->kind);
    const size_t size = member->size;

    if (member->name == NULL)
    {
        return 0;
    }
    if (floats != 0)
    {
        return size == 0 || size == floats * sizeof(float) ? floats * sizeof(float) : 0;
    }
    if (tb_data_kind_is_text(member->kind))
    {
        return size;
    }
    switch (member->kind)
    {
    case TB_DATA_KIND_BOOL:
        return size == 0 || size == sizeof(bool) ? sizeof(bool) : 0;
    case TB_DATA_KIND_INT:
        if (size == 0)
        {
            return sizeof(int32_t);
        }
        return size == 1 || size == 2 || size == 4 || size == 8 ? size : 0;
    case TB_DATA_KIND_FLOAT:
        if (size == 0)
        {
            return sizeof(float);
        }
        return size == sizeof(float) || size == sizeof(double) ? size : 0;
    case TB_DATA_KIND_ENUM:
        if (member->choices == NULL || member->choice_count == 0)
        {
            return 0;
        }
        return size == 0 || size == sizeof(int32_t) ? sizeof(int32_t) : 0;
    case TB_DATA_KIND_STRUCT:
        return member->members != NULL ? size : 0;
    case TB_DATA_KIND_STRING:
    case TB_DATA_KIND_VEC2:
    case TB_DATA_KIND_VEC3:
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
    case TB_DATA_KIND_ACTOR:
    case TB_DATA_KIND_LIST:
    case TB_DATA_KIND_MAP:
    case TB_DATA_KIND_COMPONENTS:
    case TB_DATA_KIND_ANY:
        break;
    }
    return 0;
}

static size_t tb_data_member_elements(const tb_data_member *member)
{
    return member->count > 1 ? member->count : 1;
}

static const unsigned char *tb_data_member_at(const tb_data_member *member, const void *object,
                                              size_t index)
{
    return (const unsigned char *)object + member->offset + index * tb_data_member_bytes(member);
}

static int64_t tb_data_load_int(const unsigned char *at, size_t size)
{
    int8_t one = 0;
    int16_t two = 0;
    int32_t four = 0;
    int64_t eight = 0;

    switch (size)
    {
    case 1:
        memcpy(&one, at, sizeof(one));
        return one;
    case 2:
        memcpy(&two, at, sizeof(two));
        return two;
    case 4:
        memcpy(&four, at, sizeof(four));
        return four;
    default:
        memcpy(&eight, at, sizeof(eight));
        return eight;
    }
}

/* Whether an integer fits a member's bytes; stored when `at` is not NULL. */
static bool tb_data_store_int(unsigned char *at, size_t size, int64_t value)
{
    const int8_t one = (int8_t)value;
    const int16_t two = (int16_t)value;
    const int32_t four = (int32_t)value;

    switch (size)
    {
    case 1:
        if (value < INT8_MIN || value > INT8_MAX)
        {
            return false;
        }
        if (at != NULL)
        {
            memcpy(at, &one, sizeof(one));
        }
        return true;
    case 2:
        if (value < INT16_MIN || value > INT16_MAX)
        {
            return false;
        }
        if (at != NULL)
        {
            memcpy(at, &two, sizeof(two));
        }
        return true;
    case 4:
        if (value < INT32_MIN || value > INT32_MAX)
        {
            return false;
        }
        if (at != NULL)
        {
            memcpy(at, &four, sizeof(four));
        }
        return true;
    default:
        if (at != NULL)
        {
            memcpy(at, &value, sizeof(value));
        }
        return true;
    }
}

static double tb_data_load_float(const unsigned char *at, size_t size)
{
    float narrow = 0.0f;
    double wide = 0.0;

    if (size == sizeof(float))
    {
        memcpy(&narrow, at, sizeof(narrow));
        return (double)narrow;
    }
    memcpy(&wide, at, sizeof(wide));
    return wide;
}

/* Whether a number fits a member's bytes; stored when `at` is not NULL. */
static bool tb_data_store_float(unsigned char *at, size_t size, double value)
{
    if (size == sizeof(float))
    {
        if (isfinite(value) && fabs(value) > (double)FLT_MAX)
        {
            return false;
        }
        const float narrow = (float)value;
        if (at != NULL)
        {
            memcpy(at, &narrow, sizeof(narrow));
        }
        return true;
    }
    if (at != NULL)
    {
        memcpy(at, &value, sizeof(value));
    }
    return true;
}

/* The bytes of a text before its NUL, or `size` when it has none. */
static size_t tb_data_text_length(const unsigned char *at, size_t size)
{
    size_t length = 0;

    while (length < size && at[length] != '\0')
    {
        length++;
    }
    return length;
}

/* ---------------------------------------------------------------------------
 * One element: the primitives.
 * ------------------------------------------------------------------------- */

bool tb_data_member_bounded(const tb_data_member *member)
{
    return member->minimum != 0.0 || member->maximum != 0.0;
}

bool tb_data_member_get(const tb_data_member *member, const void *object, size_t index,
                        tb_data_value *value)
{
    TB_ASSERT(member != NULL);
    TB_ASSERT(object != NULL);
    TB_ASSERT(value != NULL);
    const size_t bytes = tb_data_member_bytes(member);
    const size_t floats = tb_data_kind_floats(member->kind);

    *value = TB_LITERAL(tb_data_value){.kind = member->kind};
    if (bytes == 0 || index >= tb_data_member_elements(member) ||
        member->kind == TB_DATA_KIND_STRUCT)
    {
        return false;
    }
    const unsigned char *const at = tb_data_member_at(member, object, index);
    if (floats != 0)
    {
        memcpy(value->vector, at, floats * sizeof(float));
        return true;
    }
    if (tb_data_kind_is_text(member->kind))
    {
        size_t length = tb_data_text_length(at, bytes);
        if (length > TB_DATA_VALUE_TEXT_SIZE - 1)
        {
            length = TB_DATA_VALUE_TEXT_SIZE - 1;
        }
        memcpy(value->text, at, length);
        return true;
    }
    if (member->kind == TB_DATA_KIND_BOOL)
    {
        memcpy(&value->boolean, at, sizeof(bool));
    }
    else if (member->kind == TB_DATA_KIND_INT)
    {
        value->integer = tb_data_load_int(at, bytes);
    }
    else if (member->kind == TB_DATA_KIND_FLOAT)
    {
        value->number = tb_data_load_float(at, bytes);
    }
    else
    {
        memcpy(&value->choice, at, sizeof(int32_t));
    }
    return true;
}

/* tb_data_member_set(), which only says whether it would when `object` is NULL. */
static bool tb_data_member_store(const tb_data_member *member, void *object, size_t index,
                                 const tb_data_value *value)
{
    const size_t bytes = tb_data_member_bytes(member);
    const size_t floats = tb_data_kind_floats(member->kind);

    if (bytes == 0 || index >= tb_data_member_elements(member) ||
        member->kind == TB_DATA_KIND_STRUCT || value->kind != member->kind)
    {
        return false;
    }
    unsigned char *const at =
        object != NULL ? (unsigned char *)object + member->offset + index * bytes : NULL;
    if (floats != 0)
    {
        if (at != NULL)
        {
            memcpy(at, value->vector, floats * sizeof(float));
        }
        return true;
    }
    if (tb_data_kind_is_text(member->kind))
    {
        const size_t length = tb_str_length(value->text);
        if (length + 1 > bytes)
        {
            return false;
        }
        if (at != NULL)
        {
            memcpy(at, value->text, length + 1);
        }
        return true;
    }
    if (member->kind == TB_DATA_KIND_BOOL)
    {
        if (at != NULL)
        {
            memcpy(at, &value->boolean, sizeof(bool));
        }
        return true;
    }
    if (member->kind == TB_DATA_KIND_INT)
    {
        return tb_data_store_int(at, bytes, value->integer);
    }
    if (member->kind == TB_DATA_KIND_FLOAT)
    {
        return tb_data_store_float(at, bytes, value->number);
    }
    if (value->choice < 0 || (size_t)value->choice >= member->choice_count)
    {
        return false;
    }
    if (at != NULL)
    {
        memcpy(at, &value->choice, sizeof(int32_t));
    }
    return true;
}

bool tb_data_member_set(const tb_data_member *member, void *object, size_t index,
                        const tb_data_value *value)
{
    TB_ASSERT(member != NULL);
    TB_ASSERT(object != NULL);
    TB_ASSERT(value != NULL);
    return tb_data_member_store(member, object, index, value);
}

static const char *tb_data_number_check(const tb_data_member *member, double number)
{
    if (isnan(number))
    {
        return "not a number";
    }
    if (!tb_data_member_bounded(member))
    {
        return NULL;
    }
    if (number < member->minimum)
    {
        return "below its minimum";
    }
    return number > member->maximum ? "above its maximum" : NULL;
}

const char *tb_data_member_check(const tb_data_member *member, const tb_data_value *value)
{
    TB_ASSERT(member != NULL);
    TB_ASSERT(value != NULL);
    const size_t floats = tb_data_kind_floats(member->kind);

    if (value->kind != member->kind)
    {
        return "of another kind";
    }
    for (size_t index = 0; index < floats; index++)
    {
        const char *const reason = tb_data_number_check(member, (double)value->vector[index]);
        if (reason != NULL)
        {
            return reason;
        }
    }
    if (member->kind == TB_DATA_KIND_INT)
    {
        return tb_data_number_check(member, (double)value->integer);
    }
    if (member->kind == TB_DATA_KIND_FLOAT)
    {
        return tb_data_number_check(member, value->number);
    }
    if (member->kind == TB_DATA_KIND_ENUM &&
        (value->choice < 0 || (size_t)value->choice >= member->choice_count))
    {
        return "not one of its choices";
    }
    if (tb_data_kind_is_text(member->kind) && member->size != 0 &&
        tb_str_length(value->text) + 1 > member->size)
    {
        return "too long";
    }
    return NULL;
}

static double tb_data_keep_number(const tb_data_member *member, double number)
{
    return fmin(fmax(number, member->minimum), member->maximum);
}

void tb_data_member_keep(const tb_data_member *member, tb_data_value *value)
{
    TB_ASSERT(member != NULL);
    TB_ASSERT(value != NULL);
    const size_t floats = tb_data_kind_floats(member->kind);

    if (!tb_data_member_bounded(member) || value->kind != member->kind)
    {
        return;
    }
    for (size_t index = 0; index < floats; index++)
    {
        value->vector[index] = (float)tb_data_keep_number(member, (double)value->vector[index]);
    }
    if (member->kind == TB_DATA_KIND_INT)
    {
        value->integer = (int64_t)tb_data_keep_number(member, (double)value->integer);
    }
    else if (member->kind == TB_DATA_KIND_FLOAT)
    {
        value->number = tb_data_keep_number(member, value->number);
    }
}

/* ---------------------------------------------------------------------------
 * Where a walk is, and how it fails.
 * ------------------------------------------------------------------------- */

static size_t tb_data_walk_enter(tb_data_struct_walk *walk, const char *name)
{
    const size_t before = walk->path_length;

    walk->path_length += tb_fmt_buffer(walk->path + before, sizeof(walk->path) - before, "%s%s",
                                       before > 0 ? "." : "", name);
    if (walk->path_length >= sizeof(walk->path))
    {
        walk->path_length = sizeof(walk->path) - 1;
    }
    return before;
}

static size_t tb_data_walk_index(tb_data_struct_walk *walk, size_t index)
{
    const size_t before = walk->path_length;

    walk->path_length +=
        tb_fmt_buffer(walk->path + before, sizeof(walk->path) - before, "[%zu]", index);
    if (walk->path_length >= sizeof(walk->path))
    {
        walk->path_length = sizeof(walk->path) - 1;
    }
    return before;
}

static void tb_data_walk_leave(tb_data_struct_walk *walk, size_t before)
{
    walk->path_length = before;
    walk->path[before] = '\0';
}

/* Record a failure at the walk's place, and at a value's place in its text
 * when the source says where that is. */
static tb_data_result tb_data_walk_fail(tb_data_struct_walk *walk, tb_data_result result,
                                        const char *reason, const void *value)
{
    tb_data_struct_error *const error = walk->error;
    char where[96] = {0};

    if (error == NULL)
    {
        return result;
    }
    *error = TB_LITERAL(tb_data_struct_error){.result = result, .reason = reason};
    memcpy(error->member, walk->path, walk->path_length);
    const size_t offset = value != NULL && walk->source != NULL && walk->source->offset != NULL
                              ? walk->source->offset(value)
                              : SIZE_MAX;
    if (walk->text != NULL && offset <= walk->text_length)
    {
        error->line = 1;
        error->column = 1;
        for (size_t at = 0; at < offset; at++)
        {
            if (walk->text[at] == '\n')
            {
                error->line++;
                error->column = 0;
            }
            error->column++;
        }
        (void)tb_fmt_buffer(where, sizeof(where), "%zu:%zu: ", error->line, error->column);
    }
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s%s%s%s%s%s",
                        walk->name != NULL ? walk->name : "", walk->name != NULL ? ":" : "",
                        walk->name != NULL && where[0] == '\0' ? " " : "", where, error->member,
                        error->member[0] != '\0' ? ": " : "");
    const size_t length = tb_str_length(error->message);
    (void)tb_fmt_buffer(error->message + length, sizeof(error->message) - length, "%s", reason);
    return result;
}

static tb_data_result tb_data_walk_bad_row(tb_data_struct_walk *walk)
{
    return tb_data_walk_fail(walk, TB_DATA_INVALID, "a row that describes no member", NULL);
}

/* ---------------------------------------------------------------------------
 * Reading from a tree of values.
 * ------------------------------------------------------------------------- */

static tb_data_result tb_data_read_members(tb_data_struct_walk *walk, const tb_data_member *members,
                                           size_t count, void *object, const void *value);

/* One element from a value; stored when `object` is not NULL, and only
 * checked otherwise. */
static tb_data_result tb_data_read_element(tb_data_struct_walk *walk, const tb_data_member *member,
                                           void *object, size_t index, const void *value)
{
    const tb_data_struct_source *const source = walk->source;
    const tb_data_shape shape = source->shape(value);
    const size_t bytes = tb_data_member_bytes(member);
    const size_t floats = tb_data_kind_floats(member->kind);
    tb_data_value held = {.kind = member->kind};

    if (member->kind == TB_DATA_KIND_STRUCT)
    {
        void *const inner =
            object != NULL ? (unsigned char *)object + member->offset + index * bytes : NULL;
        return tb_data_read_members(walk, member->members, member->member_count, inner, value);
    }
    if (tb_data_kind_is_text(member->kind))
    {
        size_t length = 0;
        if (shape != TB_DATA_STRING)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "not text", value);
        }
        const char *const text = source->as_text(value, &length);
        if (length + 1 > bytes)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "too long", value);
        }
        if (length > 0 && memchr(text, '\0', length) != NULL)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "text that holds a zero byte", value);
        }
        if (object != NULL)
        {
            unsigned char *const at = (unsigned char *)object + member->offset + index * bytes;
            if (length > 0)
            {
                memcpy(at, text, length);
            }
            at[length] = '\0';
        }
        return TB_DATA_OK;
    }
    if (floats != 0)
    {
        if (shape != TB_DATA_ARRAY || source->count(value) != floats)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "not an array of its numbers", value);
        }
        for (size_t at = 0; at < floats; at++)
        {
            double number = 0.0;
            const void *const item = source->element(value, at);
            if (source->shape(item) != TB_DATA_NUMBER || !source->as_number(item, &number) ||
                fabs(number) > (double)FLT_MAX)
            {
                return tb_data_walk_fail(walk, TB_DATA_INVALID, "not an array of its numbers",
                                         item);
            }
            held.vector[at] = (float)number;
        }
    }
    else if (member->kind == TB_DATA_KIND_BOOL)
    {
        if (shape != TB_DATA_BOOL)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "neither true nor false", value);
        }
        held.boolean = source->as_bool(value);
    }
    else if (member->kind == TB_DATA_KIND_INT)
    {
        if (shape != TB_DATA_NUMBER || !source->as_int(value, &held.integer))
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "not a whole number", value);
        }
    }
    else if (member->kind == TB_DATA_KIND_FLOAT)
    {
        if (shape != TB_DATA_NUMBER || !source->as_number(value, &held.number))
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "not a number", value);
        }
    }
    else
    {
        size_t length = 0;
        const char *const text = shape == TB_DATA_STRING ? source->as_text(value, &length) : NULL;
        held.choice = -1;
        for (size_t choice = 0; text != NULL && choice < member->choice_count; choice++)
        {
            if (tb_str_length(member->choices[choice]) == length &&
                memcmp(member->choices[choice], text, length) == 0)
            {
                held.choice = (int32_t)choice;
                break;
            }
        }
    }
    const char *const reason = tb_data_member_check(member, &held);
    if (reason != NULL)
    {
        return tb_data_walk_fail(walk, TB_DATA_INVALID, reason, value);
    }
    if (!tb_data_member_store(member, object, index, &held))
    {
        return tb_data_walk_fail(walk, TB_DATA_INVALID, "more than its member holds", value);
    }
    return TB_DATA_OK;
}

static tb_data_result tb_data_read_member(tb_data_struct_walk *walk, const tb_data_member *member,
                                          void *object, const void *value)
{
    const size_t elements = tb_data_member_elements(member);

    if (tb_data_member_bytes(member) == 0)
    {
        return tb_data_walk_bad_row(walk);
    }
    if (member->count <= 1)
    {
        return tb_data_read_element(walk, member, object, 0, value);
    }
    if (walk->source->shape(value) != TB_DATA_ARRAY)
    {
        return tb_data_walk_fail(walk, TB_DATA_INVALID, "not an array", value);
    }
    /* Fewer than its count is the first of them: the rest keep their values. */
    const size_t given = walk->source->count(value);
    if (given > elements)
    {
        return tb_data_walk_fail(walk, TB_DATA_INVALID, "more elements than its count", value);
    }
    for (size_t index = 0; index < given; index++)
    {
        const size_t before = tb_data_walk_index(walk, index);
        const tb_data_result result =
            tb_data_read_element(walk, member, object, index, walk->source->element(value, index));
        if (result != TB_DATA_OK)
        {
            return result;
        }
        tb_data_walk_leave(walk, before);
    }
    return TB_DATA_OK;
}

static tb_data_result tb_data_read_members(tb_data_struct_walk *walk, const tb_data_member *members,
                                           size_t count, void *object, const void *value)
{
    const tb_data_struct_source *const source = walk->source;

    if (source->shape(value) != TB_DATA_OBJECT)
    {
        return tb_data_walk_fail(walk, TB_DATA_INVALID, "not an object", value);
    }
    const size_t keys = source->count(value);
    for (size_t index = 0; index < keys; index++)
    {
        const char *key = NULL;
        const void *const held = source->member(value, index, &key);
        const tb_data_member *member = NULL;
        for (size_t row = 0; row < count && member == NULL; row++)
        {
            if (members[row].name != NULL && tb_str_equal(members[row].name, key))
            {
                member = &members[row];
            }
        }
        const size_t before = tb_data_walk_enter(walk, key);
        if (member == NULL && !walk->pass_unknown)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "no member has this name", held);
        }
        if (member != NULL)
        {
            const tb_data_result result = tb_data_read_member(walk, member, object, held);
            if (result != TB_DATA_OK)
            {
                return result;
            }
        }
        tb_data_walk_leave(walk, before);
    }
    return TB_DATA_OK;
}

tb_data_result tb_data_struct_read(tb_data_struct_walk *walk, const tb_data_member *members,
                                   size_t count, void *object, const void *value)
{
    /* Checked whole first, so that a structure is never half read. */
    const tb_data_result result = tb_data_read_members(walk, members, count, NULL, value);
    if (result != TB_DATA_OK)
    {
        return result;
    }
    tb_data_walk_leave(walk, 0);
    return tb_data_read_members(walk, members, count, object, value);
}

/* ---------------------------------------------------------------------------
 * Writing to a tree of values.
 * ------------------------------------------------------------------------- */

/* A float as the double whose shortest text is the float's: 0.8f is
 * written as 0.8, not as the digits of its nearest double. */
static double tb_data_float_shown(float value)
{
    static const char *const formats[] = {"%.6g", "%.7g", "%.8g", "%.9g"};
    char text[40] = {0};

    for (size_t index = 0; index < sizeof(formats) / sizeof(formats[0]); index++)
    {
        double parsed = 0.0;
        const size_t length = tb_fmt_buffer(text, sizeof(text), formats[index], (double)value);
        if (tb_json_number_double(text, length, &parsed) && (float)parsed == value)
        {
            return parsed;
        }
    }
    return (double)value;
}

static tb_data_result tb_data_write_members(tb_data_struct_walk *walk,
                                            const tb_data_struct_sink *sink,
                                            const tb_data_member *members, size_t count,
                                            const void *object, void *place);

static tb_data_result tb_data_write_element(tb_data_struct_walk *walk,
                                            const tb_data_struct_sink *sink,
                                            const tb_data_member *member, const void *object,
                                            size_t index, void *place)
{
    const size_t bytes = tb_data_member_bytes(member);
    const size_t floats = tb_data_kind_floats(member->kind);
    const unsigned char *const at = tb_data_member_at(member, object, index);
    tb_data_value held = TB_ZERO;

    if (member->kind == TB_DATA_KIND_STRUCT)
    {
        return tb_data_write_members(walk, sink, member->members, member->member_count, at, place);
    }
    if (tb_data_kind_is_text(member->kind))
    {
        const size_t length = tb_data_text_length(at, bytes);
        size_t wrong = 0;
        if (length == bytes)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "text that is not ended", NULL);
        }
        if (!tb_utf8_validate((const char *)at, length, &wrong))
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "text that is not UTF-8", NULL);
        }
        sink->put_text(place, (const char *)at, length);
        return TB_DATA_OK;
    }
    (void)tb_data_member_get(member, object, index, &held);
    if (floats != 0)
    {
        for (size_t item = 0; item < floats; item++)
        {
            if (!isfinite(held.vector[item]))
            {
                return tb_data_walk_fail(walk, TB_DATA_INVALID, "a number that is not finite",
                                         NULL);
            }
        }
        sink->begin_array(place);
        for (size_t item = 0; item < floats; item++)
        {
            sink->put_number(sink->element(place), tb_data_float_shown(held.vector[item]));
        }
        sink->end_array(place);
        return TB_DATA_OK;
    }
    if (member->kind == TB_DATA_KIND_BOOL)
    {
        sink->put_bool(place, held.boolean);
    }
    else if (member->kind == TB_DATA_KIND_INT)
    {
        sink->put_int(place, held.integer);
    }
    else if (member->kind == TB_DATA_KIND_FLOAT)
    {
        if (!isfinite(held.number))
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "a number that is not finite", NULL);
        }
        sink->put_number(place, bytes == sizeof(float) ? tb_data_float_shown((float)held.number)
                                                       : held.number);
    }
    else
    {
        if (held.choice < 0 || (size_t)held.choice >= member->choice_count)
        {
            return tb_data_walk_fail(walk, TB_DATA_INVALID, "not one of its choices", NULL);
        }
        const char *const name = member->choices[held.choice];
        sink->put_text(place, name, tb_str_length(name));
    }
    return TB_DATA_OK;
}

static tb_data_result tb_data_write_members(tb_data_struct_walk *walk,
                                            const tb_data_struct_sink *sink,
                                            const tb_data_member *members, size_t count,
                                            const void *object, void *place)
{
    tb_data_result result = TB_DATA_OK;

    sink->begin_object(place);
    for (size_t row = 0; row < count && result == TB_DATA_OK; row++)
    {
        const tb_data_member *const member = &members[row];
        const size_t elements = tb_data_member_elements(member);
        if (tb_data_member_bytes(member) == 0)
        {
            result = tb_data_walk_bad_row(walk);
            break;
        }
        const size_t before = tb_data_walk_enter(walk, member->name);
        void *const destination = sink->member(place, member->name);
        if (member->count <= 1)
        {
            result = tb_data_write_element(walk, sink, member, object, 0, destination);
        }
        else
        {
            sink->begin_array(destination);
            for (size_t index = 0; index < elements && result == TB_DATA_OK; index++)
            {
                const size_t inside = tb_data_walk_index(walk, index);
                result = tb_data_write_element(walk, sink, member, object, index,
                                               sink->element(destination));
                if (result == TB_DATA_OK)
                {
                    tb_data_walk_leave(walk, inside);
                }
            }
            sink->end_array(destination);
        }
        if (result == TB_DATA_OK)
        {
            tb_data_walk_leave(walk, before);
        }
    }
    sink->end_object(place);
    return result;
}

/* A sink that keeps nothing: what a structure is written to when it is
 * only being looked through for what cannot be written. */
static void *tb_data_nowhere_place(void *place, const char *key)
{
    (void)key;
    return place;
}

static void *tb_data_nowhere_next(void *place)
{
    return place;
}

static void tb_data_nowhere_mark(void *place)
{
    (void)place;
}

static void tb_data_nowhere_bool(void *place, bool value)
{
    (void)place;
    (void)value;
}

static void tb_data_nowhere_int(void *place, int64_t value)
{
    (void)place;
    (void)value;
}

static void tb_data_nowhere_number(void *place, double value)
{
    (void)place;
    (void)value;
}

static void tb_data_nowhere_text(void *place, const char *text, size_t length)
{
    (void)place;
    (void)text;
    (void)length;
}

tb_data_result tb_data_struct_write(tb_data_struct_walk *walk, const tb_data_struct_sink *sink,
                                    const tb_data_member *members, size_t count, const void *object,
                                    void *place)
{
    static const tb_data_struct_sink nowhere = {.member = tb_data_nowhere_place,
                                                .element = tb_data_nowhere_next,
                                                .begin_object = tb_data_nowhere_mark,
                                                .end_object = tb_data_nowhere_mark,
                                                .begin_array = tb_data_nowhere_mark,
                                                .end_array = tb_data_nowhere_mark,
                                                .put_bool = tb_data_nowhere_bool,
                                                .put_int = tb_data_nowhere_int,
                                                .put_number = tb_data_nowhere_number,
                                                .put_text = tb_data_nowhere_text};
    /* Looked through whole first: a sink is given a structure or nothing,
     * never a part of one. */
    const tb_data_result result =
        tb_data_write_members(walk, &nowhere, members, count, object, place);

    if (result != TB_DATA_OK)
    {
        return result;
    }
    tb_data_walk_leave(walk, 0);
    return tb_data_write_members(walk, sink, members, count, object, place);
}

/* ---------------------------------------------------------------------------
 * Comparing and checking.
 * ------------------------------------------------------------------------- */

static bool tb_data_element_equal(const tb_data_member *member, const void *left, const void *right,
                                  size_t index)
{
    const size_t bytes = tb_data_member_bytes(member);
    const size_t floats = tb_data_kind_floats(member->kind);
    const unsigned char *const a = tb_data_member_at(member, left, index);
    const unsigned char *const b = tb_data_member_at(member, right, index);
    tb_data_value one = TB_ZERO;
    tb_data_value other = TB_ZERO;

    if (member->kind == TB_DATA_KIND_STRUCT)
    {
        return tb_data_struct_equal(member->members, member->member_count, a, b);
    }
    if (tb_data_kind_is_text(member->kind))
    {
        const size_t length = tb_data_text_length(a, bytes);
        return length == tb_data_text_length(b, bytes) && memcmp(a, b, length) == 0;
    }
    (void)tb_data_member_get(member, left, index, &one);
    (void)tb_data_member_get(member, right, index, &other);
    for (size_t item = 0; item < floats; item++)
    {
        if (one.vector[item] != other.vector[item])
        {
            return false;
        }
    }
    return one.boolean == other.boolean && one.integer == other.integer &&
           one.number == other.number && one.choice == other.choice;
}

bool tb_data_struct_equal(const tb_data_member *members, size_t count, const void *left,
                          const void *right)
{
    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(left != NULL);
    TB_ASSERT(right != NULL);
    for (size_t row = 0; row < count; row++)
    {
        const tb_data_member *const member = &members[row];
        const size_t elements = tb_data_member_elements(member);
        if (tb_data_member_bytes(member) == 0)
        {
            continue;
        }
        for (size_t index = 0; index < elements; index++)
        {
            if (!tb_data_element_equal(member, left, right, index))
            {
                return false;
            }
        }
    }
    return true;
}

static tb_data_result tb_data_check_members(tb_data_struct_walk *walk,
                                            const tb_data_member *members, size_t count,
                                            const void *object);

static tb_data_result tb_data_check_element(tb_data_struct_walk *walk, const tb_data_member *member,
                                            const void *object, size_t index)
{
    const size_t bytes = tb_data_member_bytes(member);
    const unsigned char *const at = tb_data_member_at(member, object, index);
    tb_data_value held = TB_ZERO;

    if (member->kind == TB_DATA_KIND_STRUCT)
    {
        return tb_data_check_members(walk, member->members, member->member_count, at);
    }
    if (tb_data_kind_is_text(member->kind))
    {
        return tb_data_text_length(at, bytes) == bytes
                   ? tb_data_walk_fail(walk, TB_DATA_INVALID, "text that is not ended", NULL)
                   : TB_DATA_OK;
    }
    (void)tb_data_member_get(member, object, index, &held);
    const char *const reason = tb_data_member_check(member, &held);
    return reason != NULL ? tb_data_walk_fail(walk, TB_DATA_INVALID, reason, NULL) : TB_DATA_OK;
}

static tb_data_result tb_data_check_members(tb_data_struct_walk *walk,
                                            const tb_data_member *members, size_t count,
                                            const void *object)
{
    for (size_t row = 0; row < count; row++)
    {
        const tb_data_member *const member = &members[row];
        const size_t elements = tb_data_member_elements(member);
        if (tb_data_member_bytes(member) == 0)
        {
            return tb_data_walk_bad_row(walk);
        }
        const size_t before = tb_data_walk_enter(walk, member->name);
        for (size_t index = 0; index < elements; index++)
        {
            const size_t inside = member->count > 1 ? tb_data_walk_index(walk, index) : before;
            const tb_data_result result = tb_data_check_element(walk, member, object, index);
            if (result != TB_DATA_OK)
            {
                return result;
            }
            if (member->count > 1)
            {
                tb_data_walk_leave(walk, inside);
            }
        }
        tb_data_walk_leave(walk, before);
    }
    return TB_DATA_OK;
}

tb_data_result tb_data_struct_check(const tb_data_member *members, size_t count, const void *object,
                                    tb_data_struct_error *error)
{
    tb_data_struct_walk walk = {.error = error};

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    if (error != NULL)
    {
        *error = TB_LITERAL(tb_data_struct_error){.reason = ""};
    }
    return tb_data_check_members(&walk, members, count, object);
}
