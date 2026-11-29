/* Helpers of the data model's tests: loading text, writing documents to
 * text, and finding a diagnostic. */
#ifndef DATA_FIXTURE_H
#define DATA_FIXTURE_H

#include "badger/data.h"

#include <stdbool.h>
#include <stddef.h>

/* A registry with the engine's types and formats. */
tb_data_registry *data_engine_registry(void);

/* tb_data_load() of a NUL-ended text, named "test.json" in diagnostics. */
tb_data_result data_load(const tb_data_registry *registry, const char *text, tb_data_stage stage,
                         tb_data_document **document, tb_data_diagnostics *diagnostics);

/* A document written by tb_data_save(), as a NUL-ended string for tb_free(). */
char *data_save(const tb_data_document *document);

/* tb_data_load() then tb_data_save(): the full form of a text, or NULL when
 * it does not load. For tb_free(). */
char *data_full_form(const tb_data_registry *registry, const char *text);

/* The first diagnostic of a severity, path and reason; false when there is none. */
bool data_find(const tb_data_diagnostics *diagnostics, tb_data_severity severity, const char *path,
               const char *reason, tb_data_diagnostic *found);

/* Whether a text holds another. */
bool data_contains(const char *text, const char *part);

/* Every diagnostic's message, one a line, for a failing check's context. */
void data_print(const tb_data_diagnostics *diagnostics);

#endif
