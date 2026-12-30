/* C structures and the data model's documents: a table of members
 * registered as a type's fields, and a document's nodes as the two sides of
 * the walk of data_struct.c, so that a structure fills a document of a
 * versioned format and is read back from one that was loaded and migrated. */
#include "data_struct.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Nodes as a source.
 * ------------------------------------------------------------------------- */

static tb_data_shape tb_data_node_source_shape(const void *value)
{
    return tb_data_node_shape((const tb_data_node *)value);
}

static bool tb_data_node_source_bool(const void *value)
{
    return tb_data_bool((const tb_data_node *)value);
}

static bool tb_data_node_source_int(const void *value, int64_t *out)
{
    const double number = tb_data_float((const tb_data_node *)value);

    *out = tb_data_int((const tb_data_node *)value);
    /* A node holds a number: it is whole when nothing follows its point. */
    return number == floor(number);
}

static bool tb_data_node_source_number(const void *value, double *out)
{
    *out = tb_data_float((const tb_data_node *)value);
    return true;
}

static const char *tb_data_node_source_text(const void *value, size_t *length)
{
    return tb_data_string((const tb_data_node *)value, length);
}

static size_t tb_data_node_source_count(const void *value)
{
    return tb_data_count((const tb_data_node *)value);
}

static const void *tb_data_node_source_element(const void *array, size_t index)
{
    return tb_data_at((const tb_data_node *)array, index);
}

static const void *tb_data_node_source_member(const void *object, size_t index, const char **key)
{
    *key = tb_data_key_at((const tb_data_node *)object, index);
    return tb_data_at((const tb_data_node *)object, index);
}

static const tb_data_struct_source tb_data_node_source = {.shape = tb_data_node_source_shape,
                                                          .as_bool = tb_data_node_source_bool,
                                                          .as_int = tb_data_node_source_int,
                                                          .as_number = tb_data_node_source_number,
                                                          .as_text = tb_data_node_source_text,
                                                          .count = tb_data_node_source_count,
                                                          .element = tb_data_node_source_element,
                                                          .member = tb_data_node_source_member};

/* ---------------------------------------------------------------------------
 * Nodes as a sink. A place is the node the value becomes.
 * ------------------------------------------------------------------------- */

static void *tb_data_node_sink_member(void *object, const char *key)
{
    return tb_data_put((tb_data_node *)object, key);
}

static void *tb_data_node_sink_element(void *array)
{
    return tb_data_append((tb_data_node *)array);
}

/* An object keeps the members it has: the table's are put among them. */
static void tb_data_node_sink_begin_object(void *place)
{
    if (tb_data_node_shape((const tb_data_node *)place) != TB_DATA_OBJECT)
    {
        tb_data_set_object((tb_data_node *)place);
    }
}

static void tb_data_node_sink_end(void *place)
{
    (void)place;
}

static void tb_data_node_sink_begin_array(void *place)
{
    tb_data_set_array((tb_data_node *)place);
}

static void tb_data_node_sink_bool(void *place, bool value)
{
    tb_data_set_bool((tb_data_node *)place, value);
}

static void tb_data_node_sink_int(void *place, int64_t value)
{
    tb_data_set_int((tb_data_node *)place, value);
}

static void tb_data_node_sink_number(void *place, double value)
{
    tb_data_set_float((tb_data_node *)place, value);
}

static void tb_data_node_sink_text(void *place, const char *text, size_t length)
{
    tb_data_set_string((tb_data_node *)place, text, length);
}

static const tb_data_struct_sink tb_data_node_sink = {.member = tb_data_node_sink_member,
                                                      .element = tb_data_node_sink_element,
                                                      .begin_object =
                                                          tb_data_node_sink_begin_object,
                                                      .end_object = tb_data_node_sink_end,
                                                      .begin_array = tb_data_node_sink_begin_array,
                                                      .end_array = tb_data_node_sink_end,
                                                      .put_bool = tb_data_node_sink_bool,
                                                      .put_int = tb_data_node_sink_int,
                                                      .put_number = tb_data_node_sink_number,
                                                      .put_text = tb_data_node_sink_text};

tb_data_result tb_data_struct_to_node(const tb_data_member *members, size_t count,
                                      const void *object, tb_data_node *node,
                                      tb_data_struct_error *error)
{
    tb_data_struct_walk walk = {.error = error};

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    TB_ASSERT(node != NULL);
    if (error != NULL)
    {
        *error = TB_LITERAL(tb_data_struct_error){.reason = ""};
    }
    return tb_data_struct_write(&walk, &tb_data_node_sink, members, count, object, node);
}

tb_data_result tb_data_struct_from_node(const tb_data_member *members, size_t count, void *object,
                                        const tb_data_node *node, tb_data_struct_error *error)
{
    /* A document's type may have fields the structure does not mirror. */
    tb_data_struct_walk walk = {
        .error = error, .source = &tb_data_node_source, .pass_unknown = true};

    TB_ASSERT(members != NULL || count == 0);
    TB_ASSERT(object != NULL);
    TB_ASSERT(node != NULL);
    if (error != NULL)
    {
        *error = TB_LITERAL(tb_data_struct_error){.reason = ""};
    }
    return tb_data_struct_read(&walk, members, count, object, node);
}

/* ---------------------------------------------------------------------------
 * A table as a type's fields.
 * ------------------------------------------------------------------------- */

tb_data_result tb_data_add_members(tb_data_type *type, const tb_data_member *members, size_t count)
{
    TB_ASSERT(type != NULL);
    TB_ASSERT(members != NULL || count == 0);
    for (size_t row = 0; row < count; row++)
    {
        const tb_data_member *const member = &members[row];
        const bool array = member->count > 1;
        tb_data_field_info field = {.name = member->name,
                                    .kind = array ? TB_DATA_KIND_LIST : member->kind,
                                    .doc = member->doc,
                                    .default_json = member->default_json,
                                    .choices = member->choices,
                                    .choice_count = member->choice_count,
                                    .element_kind = array ? member->kind : TB_DATA_KIND_BOOL,
                                    .type = member->type};

        if (member->kind == TB_DATA_KIND_STRUCT && member->type == NULL)
        {
            return TB_DATA_INVALID;
        }
        if (tb_data_member_bounded(member))
        {
            /* A bound that is infinite is no bound. */
            if (isfinite(member->minimum))
            {
                field.flags |= TB_DATA_FIELD_MINIMUM;
                field.minimum = member->minimum;
            }
            if (isfinite(member->maximum))
            {
                field.flags |= TB_DATA_FIELD_MAXIMUM;
                field.maximum = member->maximum;
            }
        }
        const tb_data_result result = tb_data_add_field(type, &field);
        if (result != TB_DATA_OK)
        {
            return result;
        }
    }
    return TB_DATA_OK;
}
