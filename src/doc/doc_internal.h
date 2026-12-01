/* The documentation index's parts (badger/doc.h): the index that holds what
 * a project declares, the extractor that reads it from Ruby, and the
 * renderers that show it. */
#ifndef TB_DOC_INTERNAL_H
#define TB_DOC_INTERNAL_H

#include "badger/doc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One declaration the extractor found, for the index to add or merge. The
 * strings are borrowed for the call; NULL ones are "". */
typedef struct tb_doc_declaration
{
    tb_doc_kind kind;
    const char *name;
    tb_doc_entry *parent;
    const char *declaration;
    const char *parameters;
    const char *superclass;
    const char *type;
    const char *doc;
    const char *file;
    uint32_t line;
    uint32_t end_line; /* 0 for `line` */
    tb_doc_access access;
    bool internal;
} tb_doc_declaration;

/* Adds a declaration to the index, or merges it into the entry of the same
 * kind and path: a module or class opened again, a method defined again. A
 * merged entry takes the new declaration's place when it has a doc and the
 * entry has none, and stays internal only while every declaration is.
 * Returns the entry, which the index owns. */
tb_doc_entry *tb_doc_index_declare(tb_doc_index *index, const tb_doc_declaration *declaration);

/* The module or class at a path, made a module without a doc when the index
 * has none: the namespaces a path such as `module A::B` names. NULL for "". */
tb_doc_entry *tb_doc_index_namespace(tb_doc_index *index, const char *path, const char *file,
                                     uint32_t line, bool internal);

/* Sets an entry's access, as `private(:name)` does after its def. */
void tb_doc_index_set_access(tb_doc_index *index, const tb_doc_entry *parent, tb_doc_kind kind,
                             const char *name, tb_doc_access access);

/* Sets where an entry's source ends, when the entry's place is the
 * declaration on `line` of `file`: a module or class opened again elsewhere
 * keeps the end of the declaration it shows. */
void tb_doc_index_close(tb_doc_entry *entry, const char *file, uint32_t line, uint32_t end_line);

/* Keeps a source the index read, for tb_doc_render_source(). */
void tb_doc_index_keep_source(tb_doc_index *index, const char *file, const char *text,
                              size_t length);

/* A source the index read, or NULL. */
const char *tb_doc_index_source(const tb_doc_index *index, const char *file, size_t *length);

/* Keeps a problem of a file. */
void tb_doc_index_add_problem(tb_doc_index *index, const char *file, uint32_t line,
                              const char *message);

/* Works out which entries are exported, after declarations were added. */
void tb_doc_index_refresh(tb_doc_index *index);

/* Reads one source, normalized to "\n" line ends, into the index. */
tb_doc_result tb_doc_extract(tb_doc_index *index, const char *file, const char *text,
                             size_t length);

/* The first sentence of a doc, on one line, in memory of the engine's heap. */
char *tb_doc_summary_of(const char *doc);

/* The entry's separator from its parent in its path: "::", "." or "#". */
const char *tb_doc_separator_of(tb_doc_kind kind);

#endif
