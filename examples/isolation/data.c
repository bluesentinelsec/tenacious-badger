/* The data model is used with no project, no scene and no file on disk: a
 * registry is all this program names. It describes a record of its own,
 * reads one from text, and finds the value the text gave and the default
 * the text left out; then a record the description forbids is refused,
 * with where and why. */
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

#define FORMAT_NAME "isolation-volume"

static const char good_text[] = "{\"format\":\"" FORMAT_NAME "\",\"version\":1,\"name\":\"music\"}";
/* A level the description's range forbids. */
static const char bad_text[] =
    "{\"format\":\"" FORMAT_NAME "\",\"version\":1,\"name\":\"music\",\"level\":7.5}";

/* Describe the record: a name, and a level from 0 to 1 that is 0.5 when a
 * file does not say. */
static bool describe_volume(tb_data_registry *registry)
{
    tb_data_type *volume = NULL;

    return tb_data_define_type(registry, &(tb_data_type_info){.name = "volume"}, &volume) ==
               TB_DATA_OK &&
           tb_data_add_field(volume, &(tb_data_field_info){.name = "name",
                                                           .kind = TB_DATA_KIND_STRING,
                                                           .requirement = TB_DATA_REQUIRED}) ==
               TB_DATA_OK &&
           tb_data_add_field(
               volume, &(tb_data_field_info){.name = "level",
                                             .kind = TB_DATA_KIND_FLOAT,
                                             .default_json = "0.5",
                                             .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM,
                                             .minimum = 0,
                                             .maximum = 1}) == TB_DATA_OK &&
           tb_data_define_format(
               registry,
               &(tb_data_format_info){.name = FORMAT_NAME, .version = 1, .root_type = "volume"}) ==
               TB_DATA_OK;
}

int main(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_document *refused = NULL;
    const tb_data_node *root = NULL;
    size_t name_length = 0;
    int status = EXIT_FAILURE;

    if (!describe_volume(registry))
    {
        (void)tb_fmt_print_error("isolation_data: the record could not be described\n");
        goto cleanup;
    }
    if (tb_data_load(registry, good_text, sizeof(good_text) - 1, NULL, &document, diagnostics) !=
        TB_DATA_OK)
    {
        (void)tb_fmt_print_error("isolation_data: a record that is right was refused\n");
        goto cleanup;
    }
    root = tb_data_root(document);
    if (!tb_str_equal(tb_data_string(tb_data_get(root, "name"), &name_length), "music") ||
        tb_data_float(tb_data_get(root, "level")) != 0.5 ||
        !tb_data_node_defaulted(tb_data_get(root, "level")))
    {
        (void)tb_fmt_print_error("isolation_data: the record does not hold what was read\n");
        goto cleanup;
    }
    tb_data_diagnostics_clear(diagnostics);
    if (tb_data_load(registry, bad_text, sizeof(bad_text) - 1, NULL, &refused, diagnostics) !=
            TB_DATA_INVALID ||
        tb_data_diagnostics_errors(diagnostics) != 1)
    {
        (void)tb_fmt_print_error("isolation_data: a level out of range was not refused\n");
        goto cleanup;
    }
    (void)tb_fmt_print("isolation_data: read \"music\" at its default level, and refused a level "
                       "out of range\n");
    status = EXIT_SUCCESS;

cleanup:
    tb_data_document_destroy(refused);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
    return status;
}
