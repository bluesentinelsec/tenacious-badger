/* Diagnostics: every error and warning a load or a check finds, each with
 * its file, place, JSON path, reason and message. */
#include "data_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

typedef struct tb_data_entry
{
    tb_data_severity severity;
    char *file;
    char *path;
    size_t line;
    size_t column;
    const char *reason;
    char *detail;
    char *message;
} tb_data_entry;

struct tb_data_diagnostics
{
    tb_data_entry *entries;
    size_t count;
    size_t capacity;
    size_t errors;
    size_t warnings;
    bool truncated; /* the last entry says the rest were left out */
};

tb_data_diagnostics *tb_data_diagnostics_create(void)
{
    return (tb_data_diagnostics *)tb_calloc(1, sizeof(tb_data_diagnostics));
}

void tb_data_diagnostics_clear(tb_data_diagnostics *diagnostics)
{
    TB_ASSERT(diagnostics != NULL);
    for (size_t index = 0; index < diagnostics->count; index++)
    {
        tb_data_entry *const entry = &diagnostics->entries[index];
        tb_str_free(NULL, entry->file);
        tb_str_free(NULL, entry->path);
        tb_str_free(NULL, entry->detail);
        tb_str_free(NULL, entry->message);
    }
    diagnostics->count = 0;
    diagnostics->errors = 0;
    diagnostics->warnings = 0;
    diagnostics->truncated = false;
}

void tb_data_diagnostics_destroy(tb_data_diagnostics *diagnostics)
{
    if (diagnostics == NULL)
    {
        return;
    }
    tb_data_diagnostics_clear(diagnostics);
    tb_free(diagnostics->entries);
    tb_free(diagnostics);
}

size_t tb_data_diagnostics_count(const tb_data_diagnostics *diagnostics)
{
    TB_ASSERT(diagnostics != NULL);
    return diagnostics->count;
}

size_t tb_data_diagnostics_errors(const tb_data_diagnostics *diagnostics)
{
    TB_ASSERT(diagnostics != NULL);
    return diagnostics->errors;
}

size_t tb_data_diagnostics_warnings(const tb_data_diagnostics *diagnostics)
{
    TB_ASSERT(diagnostics != NULL);
    return diagnostics->warnings;
}

void tb_data_diagnostics_at(const tb_data_diagnostics *diagnostics, size_t index,
                            tb_data_diagnostic *diagnostic)
{
    TB_ASSERT(diagnostics != NULL && diagnostic != NULL);
    TB_ASSERT(index < diagnostics->count);
    const tb_data_entry *const entry = &diagnostics->entries[index];
    *diagnostic = TB_LITERAL(tb_data_diagnostic){.severity = entry->severity,
                                                 .file = entry->file,
                                                 .path = entry->path,
                                                 .line = entry->line,
                                                 .column = entry->column,
                                                 .reason = entry->reason,
                                                 .detail = entry->detail,
                                                 .message = entry->message};
}

/* "file:line:column: error: path: reason \"detail\"", each part there when it is. */
static char *tb_data_message(const tb_data_entry *entry)
{
    char place[64] = {0};
    const char *const level = entry->severity == TB_DATA_ERROR ? "error" : "warning";
    const char *const file_separator = entry->file[0] != '\0' ? ":" : "";
    const char *const path_separator = entry->path[0] != '\0' ? ": " : "";

    if (entry->line > 0)
    {
        (void)tb_fmt_buffer(place, sizeof(place), "%zu:%zu:", entry->line, entry->column);
    }
    if (entry->detail[0] != '\0')
    {
        return tb_fmt_string(NULL, "%s%s%s%s%s: %s%s%s \"%s\"", entry->file, file_separator, place,
                             entry->file[0] != '\0' || place[0] != '\0' ? " " : "", level,
                             entry->path, path_separator, entry->reason, entry->detail);
    }
    return tb_fmt_string(NULL, "%s%s%s%s%s: %s%s%s", entry->file, file_separator, place,
                         entry->file[0] != '\0' || place[0] != '\0' ? " " : "", level, entry->path,
                         path_separator, entry->reason);
}

void tb_data_report_plain(tb_data_diagnostics *diagnostics, tb_data_severity severity,
                          const char *file_name, size_t line, size_t column, const char *path,
                          const char *reason, const char *detail)
{
    tb_data_entry entry = TB_ZERO;

    if (diagnostics == NULL)
    {
        return;
    }
    if (severity == TB_DATA_ERROR)
    {
        diagnostics->errors++;
    }
    else
    {
        diagnostics->warnings++;
    }
    if (diagnostics->truncated)
    {
        return;
    }
    if (diagnostics->count == TB_DATA_MOST_DIAGNOSTICS)
    {
        /* One more entry says so; the counts go on counting. */
        diagnostics->truncated = true;
        severity = TB_DATA_WARNING;
        line = 0;
        column = 0;
        path = "";
        reason = "too many diagnostics; the rest are left out";
        detail = NULL;
    }
    if (diagnostics->count == diagnostics->capacity)
    {
        const size_t capacity = diagnostics->capacity == 0 ? 16 : diagnostics->capacity * 2;
        diagnostics->entries = (tb_data_entry *)tb_realloc_array(diagnostics->entries, capacity,
                                                                 sizeof(tb_data_entry));
        diagnostics->capacity = capacity;
    }
    entry = TB_LITERAL(tb_data_entry){.severity = severity,
                                      .file = tb_str_dup(NULL, file_name != NULL ? file_name : ""),
                                      .path = tb_str_dup(NULL, path != NULL ? path : ""),
                                      .line = line,
                                      .column = column,
                                      .reason = reason,
                                      .detail = tb_str_dup(NULL, detail != NULL ? detail : "")};
    entry.message = tb_data_message(&entry);
    diagnostics->entries[diagnostics->count] = entry;
    diagnostics->count++;
}
