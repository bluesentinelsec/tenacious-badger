/* The scenes a host runs: the program's entries, then its native plugins
 * (tb_host_plugin) as entries of the Plugins row, each plugin checked
 * first: its ABI, its required fields, and a name of its own. The command
 * line builds it once for the studio and its checks; the home screen and
 * the director see only entries.
 *
 * Threading: externally synchronized; the command line builds one, on the
 * main thread. */
#ifndef TB_HOST_PLUGINS_H
#define TB_HOST_PLUGINS_H

#include "badger/host.h"

#include <stdbool.h>
#include <stddef.h>

/* The bytes of a refusal's message. */
#define TB_HOST_CATALOG_ERROR_CAPACITY 256u

/* The entries and categories a host is given. Zeroed is empty; made by
 * tb_host_catalog_build(), released by tb_host_catalog_release(). */
typedef struct tb_host_catalog
{
    tb_host_entry *entries;  /* The program's, then a plugin's each. */
    size_t entry_count;      /* Number of `entries`. */
    const char **categories; /* The program's, then the plugins' when there are any. */
    size_t category_count;   /* Number of `categories`. */
} tb_host_catalog;

/* Build the catalog of `program`'s entries and plugins. Returns false, with
 * `catalog` empty and `error` saying which plugin was refused and why, for
 * a plugin of another ABI, one missing a required field or whose name is
 * not a lower-case word, or a name two scenes share. */
bool tb_host_catalog_build(const tb_host_program *program, tb_host_catalog *catalog,
                           char error[TB_HOST_CATALOG_ERROR_CAPACITY]);

/* Release what tb_host_catalog_build() made, and leave it empty; an empty
 * catalog may be given. */
void tb_host_catalog_release(tb_host_catalog *catalog);

/* The plugin of `program` named `name`, or NULL for none. */
const tb_host_plugin *tb_host_plugin_find(const tb_host_program *program, const char *name);

#endif
