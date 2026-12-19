/* What the sources of the data model's C structures share: a tree of values
 * a structure is read from, a tree it is written to, and the walk of a
 * table of members between a structure and either. JSON and a document's
 * nodes are each one of both, so a structure is read and written by one
 * piece of code whatever holds its values. */
#ifndef TB_DATA_STRUCT_H
#define TB_DATA_STRUCT_H

#include "badger/data.h"

/* A tree of values a structure is read from. A value is a pointer of the
 * source's own. */
typedef struct tb_data_struct_source
{
    tb_data_shape (*shape)(const void *value);
    bool (*as_bool)(const void *value);
    bool (*as_int)(const void *value, int64_t *out); /* false for no whole number */
    bool (*as_number)(const void *value, double *out);
    const char *(*as_text)(const void *value, size_t *length);
    size_t (*count)(const void *value);
    const void *(*element)(const void *array, size_t index);
    const void *(*member)(const void *object, size_t index, const char **key);
    /* Where the value began in the text it was parsed from; SIZE_MAX for none. */
    size_t (*offset)(const void *value);
} tb_data_struct_source;

/* A tree of values a structure is written to. A place is a pointer of the
 * sink's own, where one value is due. */
typedef struct tb_data_struct_sink
{
    void *(*member)(void *object, const char *key); /* the place of a member's value */
    void *(*element)(void *array);                  /* the place of the next element */
    void (*begin_object)(void *place);
    void (*end_object)(void *place);
    void (*begin_array)(void *place);
    void (*end_array)(void *place);
    void (*put_bool)(void *place, bool value);
    void (*put_int)(void *place, int64_t value);
    void (*put_number)(void *place, double value);
    void (*put_text)(void *place, const char *text, size_t length);
} tb_data_struct_sink;

/* A walk under way: where it is, for the error, and what it reads. */
typedef struct tb_data_struct_walk
{
    tb_data_struct_error *error; /* May be NULL. */
    const tb_data_struct_source *source;
    const char *name; /* The text's name, for the message; may be NULL. */
    const char *text; /* The text the source was parsed from; may be NULL. */
    size_t text_length;
    bool pass_unknown; /* A key no member has is passed by, not refused. */
    char path[TB_DATA_STRUCT_MEMBER_CAPACITY];
    size_t path_length;
} tb_data_struct_walk;

/* Read a structure from a source's object: checked whole first, then set. */
tb_data_result tb_data_struct_read(tb_data_struct_walk *walk, const tb_data_member *members,
                                   size_t count, void *object, const void *value);

/* Write a structure to a sink's place as an object. */
tb_data_result tb_data_struct_write(tb_data_struct_walk *walk, const tb_data_struct_sink *sink,
                                    const tb_data_member *members, size_t count, const void *object,
                                    void *place);

/* Whether a member's range holds. */
bool tb_data_member_bounded(const tb_data_member *member);

#endif
