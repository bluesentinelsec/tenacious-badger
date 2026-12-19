/* The data model's internals: the registry's types, fields and formats, the
 * nodes of documents, and the check that reads and fills them. */
#ifndef TB_DATA_INTERNAL_H
#define TB_DATA_INTERNAL_H

#include "badger/arena.h"
#include "badger/data.h"
#include "badger/json.h"

#include "../core/blocks.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* JSON nesting a file may have: deep enough for actors 32 deep, each an
 * object in a map of children, with their components' values. */
#define TB_DATA_MOST_DEPTH 160u
/* Bytes of a file's text at most. */
#define TB_DATA_MOST_BYTES ((size_t)64 << 20)
/* Bytes of a name: a type's, a field's, a format's. */
#define TB_DATA_MOST_NAME 128u

typedef struct tb_data_field tb_data_field;

struct tb_data_node
{
    tb_data_shape shape;
    tb_data_document *document;
    tb_data_node *parent;       /* NULL for a root */
    const tb_data_field *field; /* what it is the value of, once checked */
    const tb_data_type *type;   /* of an object, once checked */
    size_t offset;              /* where it began in the text */
    bool located;               /* it came from the text */
    bool defaulted;             /* the check filled it in */
    bool boolean;
    bool integral; /* `integer` holds the number exactly */
    double number;
    int64_t integer;
    char *text;           /* a string; a number's text as read, or NULL */
    size_t length;        /* bytes of `text` */
    tb_data_node **items; /* an array's values, an object's members' */
    char **keys;          /* an object's keys, NUL-ended */
    size_t count;
    size_t capacity;
};

struct tb_data_document
{
    tb_blocks blocks;                 /* its registry's, copied */
    const tb_data_registry *registry; /* NULL for a type's defaults */
    tb_arena *arena;
    tb_data_node *root;
    char *format;
    int64_t file_version;
    char *text; /* the text it was read from, for diagnostics; NULL for none */
    size_t text_length;
    char *file_name; /* NULL for none */
};

struct tb_data_field
{
    tb_data_field_info info;     /* its strings and choices in the type's arena */
    tb_data_node *default_value; /* in the type's defaults; NULL for a struct's own */
    tb_data_field *element;      /* a list's or a map's element */
};

struct tb_data_type
{
    tb_data_type_info info; /* its strings in `defaults`' arena */
    tb_data_registry *registry;
    tb_data_document *defaults; /* holds the type's strings, fields and defaults */
    tb_data_field **fields;
    size_t field_count;
    size_t field_capacity;
};

typedef struct tb_data_migration
{
    int64_t from;
    tb_data_migration_function *function;
    void *context;
} tb_data_migration;

typedef struct tb_data_format
{
    tb_data_format_info info; /* its strings those below */
    char *name;
    char *root_type;
    char *doc; /* NULL for none */
    tb_data_migration *migrations;
    size_t migration_count;
} tb_data_format;

struct tb_data_registry
{
    /* Where the registry, its types and formats, and the documents made
     * with it come from, their arenas aside. */
    tb_blocks blocks;
    tb_data_type **types; /* in the order of their names */
    size_t type_count;
    size_t type_capacity;
    tb_data_format **formats;
    size_t format_count;
    size_t format_capacity;
};

struct tb_data_check
{
    const tb_data_registry *registry;
    tb_data_document *document;
    tb_data_stage stage;
    struct tb_vfs *vfs;
    tb_data_diagnostics *diagnostics; /* NULL for none */
    size_t errors;
    size_t depth;
};

/* Where a byte is in a text of a length, or the length when it is not there. */
size_t tb_data_find_char(const char *text, size_t begin, size_t length, char character);

/* Registry. */
const tb_data_format *tb_data_find_format(const tb_data_registry *registry, const char *name);
bool tb_data_valid_type_name(const char *name);
bool tb_data_valid_field_name(const char *name);
/* An actor's path: IDs separated by `/`. */
bool tb_data_valid_actor_path(const char *text);

/* Documents and nodes. */
tb_data_document *tb_data_document_new(const tb_blocks *blocks, const tb_data_registry *registry);
/* data_registry.c: the memory of a registry, which what is made with it
 * takes: a document, a scene. */
const tb_blocks *tb_data_registry_blocks(const tb_data_registry *registry);
tb_data_node *tb_data_node_new(tb_data_document *document, tb_data_node *parent);
char *tb_data_copy_text(tb_data_document *document, const char *text, size_t length);
/* A deep copy of a node, without recursion, into another document. */
tb_data_node *tb_data_node_copy(tb_data_document *document, tb_data_node *parent,
                                const tb_data_node *source);
/* A JSON document's value as nodes, without recursion. */
tb_data_node *tb_data_node_from_json(tb_data_document *document, const tb_json_value *json);
/* The line and column of a node, from 1; false for a node not in the text. */
bool tb_data_node_locate(const tb_data_node *node, size_t *line, size_t *column);
/* Members' positions in an order: by key, or by an integer field then key. */
void tb_data_sorted_members(const tb_data_node *object, const char *order_field, size_t *order);

/* A node as it is, no field describing it, to a writer. */
tb_data_result tb_data_write_node(tb_json_writer *writer, const tb_data_node *node);

/* Checks. */
void tb_data_check_value(tb_data_check *check, tb_data_node *node, const tb_data_field *field);
void tb_data_check_struct(tb_data_check *check, tb_data_node *object, const tb_data_type *type);
void tb_data_report(tb_data_check *check, tb_data_severity severity, const tb_data_node *node,
                    const char *key, const char *reason, const char *detail);
/* Report with no node: a fault of the file as a whole. */
void tb_data_report_plain(tb_data_diagnostics *diagnostics, tb_data_severity severity,
                          const char *file_name, size_t line, size_t column, const char *path,
                          const char *reason, const char *detail);

/* A type and its fields, from a table: the engine's own registrations. */
tb_data_result tb_data_define_table(tb_data_registry *registry, const tb_data_type_info *info,
                                    const tb_data_field_info *fields, size_t count);
#define TB_DATA_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* The engine's registrations, one file each. */
tb_data_result tb_data_register_components(tb_data_registry *registry);
tb_data_result tb_data_register_project(tb_data_registry *registry);
tb_data_result tb_data_register_scene(tb_data_registry *registry);

#endif
