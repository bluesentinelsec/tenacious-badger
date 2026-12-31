#include "data_fixture.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"

#include <string.h>

tb_data_registry *data_engine_registry(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    return registry;
}

tb_data_result data_load(const tb_data_registry *registry, const char *text, tb_data_stage stage,
                         tb_data_document **document, tb_data_diagnostics *diagnostics)
{
    const tb_data_load_options options = {.file_name = "test.json", .stage = stage};
    return tb_data_load(registry, text, tb_str_length(text), &options, document, diagnostics);
}

char *data_save(const tb_data_document *document)
{
    tb_stream sink = {0};
    size_t length = 0;
    const unsigned char *bytes = NULL;
    char *text = NULL;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_data_save(document, &sink), ==, TB_DATA_OK);
    bytes = tb_stream_buffer_bytes(&sink, &length);
    text = (char *)tb_malloc(length + 1);
    if (length > 0)
    {
        memcpy(text, bytes, length);
    }
    text[length] = '\0';
    (void)tb_stream_close(&sink);
    return text;
}

char *data_full_form(const tb_data_registry *registry, const char *text)
{
    tb_data_document *document = NULL;
    char *saved = NULL;

    if (data_load(registry, text, TB_DATA_STAGE_EDIT, &document, NULL) != TB_DATA_OK)
    {
        return NULL;
    }
    saved = data_save(document);
    tb_data_document_destroy(document);
    return saved;
}

bool data_find(const tb_data_diagnostics *diagnostics, tb_data_severity severity, const char *path,
               const char *reason, tb_data_diagnostic *found)
{
    tb_data_diagnostic diagnostic = TB_ZERO;

    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        if (diagnostic.severity == severity && tb_str_equal(diagnostic.path, path) &&
            tb_str_equal(diagnostic.reason, reason))
        {
            if (found != NULL)
            {
                *found = diagnostic;
            }
            return true;
        }
    }
    return false;
}

void data_print(const tb_data_diagnostics *diagnostics)
{
    tb_data_diagnostic diagnostic = TB_ZERO;

    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        (void)tb_fmt_print("    %s\n", diagnostic.message);
    }
}

bool data_contains(const char *text, const char *part)
{
    return tb_str_find(text, 0, TB_STR_END, part) != TB_STR_NOT_FOUND;
}
